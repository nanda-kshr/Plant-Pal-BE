import type { Db, ObjectId } from "mongodb";

export const ML_PER_SECOND = 25;

export interface PlantPresetSeed {
    name: string;
    category: string;
    defaultWaterInterval: number;
    defaultWaterDuration: number;
    recommendedWaterMl: number;
}

const RAW_PRESETS: Array<[string, string, number, number]> = [
    ["Monstera", "Tropical", 3, 6],
    ["Snake Plant", "Succulent", 7, 5],
    ["Pothos", "Foliage", 3, 5],
    ["Peace Lily", "Flowering", 2, 6],
    ["Fiddle Leaf Fig", "Foliage", 4, 8],
    ["Aloe Vera", "Succulent", 7, 4],
    ["Succulent", "Succulent", 7, 3],
    ["Cactus", "Succulent", 10, 3],
    ["Spider Plant", "Foliage", 3, 5],
    ["Rubber Plant", "Foliage", 4, 6],
    ["ZZ Plant", "Foliage", 7, 5],
    ["Jade Plant", "Succulent", 7, 4],
    ["Boston Fern", "Fern", 2, 6],
    ["Calathea", "Tropical", 2, 6],
    ["Philodendron", "Tropical", 3, 5],
    ["Orchid", "Flowering", 5, 4],
    ["Bamboo Palm", "Palm", 3, 7],
    ["Money Plant", "Foliage", 3, 5],
    ["Tulsi", "Herb", 1, 5],
    ["Basil", "Herb", 1, 5],
    ["Mint", "Herb", 1, 6],
    ["Rosemary", "Herb", 3, 5],
    ["Lavender", "Herb", 4, 5],
    ["Rose", "Flowering", 2, 7],
    ["Tomato", "Vegetable", 1, 8],
    ["Hibiscus", "Flowering", 2, 6],
    ["Areca Palm", "Palm", 3, 7],
    ["Bougainvillea", "Flowering", 3, 6],
];

export const PLANT_PRESET_SEEDS: PlantPresetSeed[] = RAW_PRESETS.map(
    ([name, category, defaultWaterInterval, defaultWaterDuration]) => ({
        name,
        category,
        defaultWaterInterval,
        defaultWaterDuration,
        recommendedWaterMl: defaultWaterDuration * ML_PER_SECOND,
    })
);

export async function ensurePlantPresetsSeeded(db: Db): Promise<void> {
    const col = db.collection("plant_presets");
    const count = await col.estimatedDocumentCount();
    if (count === 0) {
        await col.insertMany(PLANT_PRESET_SEEDS);
    }
}

export interface PlantHealthFields {
    healthScore: number;
    healthStatus: "Healthy" | "Needs Attention" | "Critical" | "Overwatered";
    expectedWaterMl: number;
    lastWaterMl: number;
    windowWaterMl: number;
    isOverwatered: boolean;
}

export function getIntervalHours(plant: Record<string, unknown>): number {
    const waterInterval =
        typeof plant.waterInterval === "number" && plant.waterInterval >= 0
            ? plant.waterInterval
            : 1;
    return (waterInterval > 0 ? waterInterval : 1) * 24;
}

export function computePlantHealth(
    plant: Record<string, unknown>,
    nowMs = Date.now(),
    windowWaterMl?: number
): PlantHealthFields {
    const waterDuration =
        typeof plant.waterDuration === "number" && plant.waterDuration > 0
            ? plant.waterDuration
            : 5;

    const expectedWaterMl = waterDuration * ML_PER_SECOND;
    const lastWaterMl =
        typeof plant.lastWaterMl === "number"
            ? plant.lastWaterMl
            : typeof plant.lastWater === "number"
            ? plant.lastWater
            : 0;
    const effectiveWaterMl = typeof windowWaterMl === "number" ? windowWaterMl : lastWaterMl;

    let recencyScore = 0;
    if (plant.wateredAt) {
        const wateredMs = new Date(plant.wateredAt as string | Date).getTime();
        if (!Number.isNaN(wateredMs)) {
            const elapsedHours = Math.max(0, (nowMs - wateredMs) / 3_600_000);
            const intervalHours = getIntervalHours(plant);
            const ratio = elapsedHours / intervalHours;

            if (ratio <= 0) {
                recencyScore = 100;
            } else if (ratio <= 1) {
                recencyScore = 100 - 60 * ratio;
            } else if (ratio < 1.67) {
                recencyScore = 40 * (1 - (ratio - 1) / 0.67);
            } else {
                recencyScore = 0;
            }
        }
    }

    const volumeRatio = expectedWaterMl > 0 ? Math.min(1.0, Math.max(0, effectiveWaterMl / expectedWaterMl)) : 1.0;
    const overwaterRatio = expectedWaterMl > 0 ? effectiveWaterMl / expectedWaterMl : 0;
    const isOverwatered = overwaterRatio > 1.25;
    const overwaterPenalty = isOverwatered ? Math.min(60, Math.round((overwaterRatio - 1.25) * 40)) : 0;

    const rawScore = Math.round(recencyScore * (0.7 + 0.3 * volumeRatio)) - overwaterPenalty;
    const healthScore = Math.max(0, Math.min(100, rawScore));

    const healthStatus: PlantHealthFields["healthStatus"] = isOverwatered
        ? "Overwatered"
        : healthScore >= 70
        ? "Healthy"
        : healthScore >= 40
        ? "Needs Attention"
        : "Critical";

    return {
        healthScore,
        healthStatus,
        expectedWaterMl,
        lastWaterMl,
        windowWaterMl: effectiveWaterMl,
        isOverwatered,
    };
}

export async function getWindowWaterMl(
    db: Db,
    plant: Record<string, unknown>,
    plantId: ObjectId,
    userId: ObjectId,
    nowMs = Date.now()
): Promise<number> {
    const windowStart = new Date(nowMs - getIntervalHours(plant) * 3_600_000);
    const recentLogs = await db
        .collection("water_logs")
        .find(
            { plant_id: plantId, user_id: userId, loggedAt: { $gte: windowStart } },
            { projection: { waterMl: 1, water: 1 } }
        )
        .toArray();
    return recentLogs.reduce(
        (sum, l) => sum + (typeof l.waterMl === "number" ? l.waterMl : typeof l.water === "number" ? l.water : 0),
        0
    );
}
