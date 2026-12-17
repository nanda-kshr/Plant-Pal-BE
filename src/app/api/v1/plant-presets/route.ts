import { NextResponse } from "next/server";
import type { NextRequest } from "next/server";
import clientPromise from "@/lib/db";
import { ensurePlantPresetsSeeded } from "@/lib/plant-helpers";

function escapeRegex(value: string): string {
    return value.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
}

export async function GET(req: NextRequest) {
    const client = clientPromise;
    const db = client.db("plant_pal");

    await ensurePlantPresetsSeeded(db);

    const url = new URL(req.url);
    const q = (url.searchParams.get("q") || "").trim();
    const category = (url.searchParams.get("category") || "").trim();

    const filter: Record<string, unknown> = {};
    if (q) {
        filter.name = { $regex: escapeRegex(q), $options: "i" };
    }
    if (category) {
        filter.category = { $regex: `^${escapeRegex(category)}$`, $options: "i" };
    }

    const presets = await db
        .collection("plant_presets")
        .find(filter)
        .sort({ name: 1 })
        .toArray();

    return NextResponse.json({ presets }, { status: 200 });
}
