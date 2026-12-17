import { NextResponse } from "next/server";
import type { NextRequest } from "next/server";
import clientPromise from "@/lib/db";
import { ObjectId } from "mongodb";
import { computePlantHealth, ensurePlantPresetsSeeded, getIntervalHours } from "@/lib/plant-helpers";


export async function POST(req: NextRequest){
    const client = clientPromise;
    const db = client.db('plant_pal');
    const user_id = new ObjectId(req.headers.get("user_id") || '');

    let body: { name?: string; nickname?: string; preset_id?: string; waterInterval?: number; waterDuration?: number };
    try {
        body = await req.json();
    } catch {
        return NextResponse.json({ message: 'Invalid JSON body' }, { status: 400 });
    }

    const { preset_id } = body;
    let name = typeof body.name === 'string' ? body.name.trim() : '';
    const nickname = typeof body.nickname === 'string' ? body.nickname.trim() : '';
    let waterInterval = body.waterInterval;
    let waterDuration = body.waterDuration;
    let presetObjectId: ObjectId | null = null;

    if (preset_id !== undefined && preset_id !== null && preset_id !== '') {
        if (typeof preset_id !== 'string' || !ObjectId.isValid(preset_id)) {
            return NextResponse.json({ message: 'Preset not found' }, { status: 404 });
        }
        await ensurePlantPresetsSeeded(db);
        const preset = await db.collection("plant_presets").findOne({ _id: new ObjectId(preset_id) });
        if (!preset) {
            return NextResponse.json({ message: 'Preset not found' }, { status: 404 });
        }
        presetObjectId = preset._id;
        if (!name) name = String(preset.name || '');
        if (waterInterval === undefined) waterInterval = preset.defaultWaterInterval;
        if (waterDuration === undefined) waterDuration = preset.defaultWaterDuration;
    } else {
        if (!name || !nickname) {
            return NextResponse.json({ message: 'name and nickname are required for custom plants' }, { status: 400 });
        }
        if (waterInterval === undefined) waterInterval = 1;
        if (waterDuration === undefined) waterDuration = 5;
    }

    if (typeof waterInterval !== 'number' || !Number.isInteger(waterInterval) || waterInterval < 0) {
        return NextResponse.json({ message: 'waterInterval must be a non-negative integer' }, { status: 400 });
    }
    if (typeof waterDuration !== 'number' || !Number.isInteger(waterDuration) || waterDuration < 1 || waterDuration > 600) {
        return NextResponse.json({ message: 'waterDuration must be an integer between 1 and 600' }, { status: 400 });
    }

    if (nickname) {
        const nicknameLower = nickname.toLowerCase();
        const existing = await db.collection("plants").findOne({
            $expr: { $eq: [{ $toLower: '$nickname' }, nicknameLower] },
            status: 'active'
        });
        if (existing) {
            return NextResponse.json({ message: 'nickname already exists' }, { status: 400 });
        }
    }

    const doc = {
        user_id,
        name,
        nickname,
        preset_id: presetObjectId,
        waterInterval,
        waterDuration,
        status: 'active',
        createdAt: new Date()
    };
    const new_plant = await db.collection("plants").insertOne(doc);
    const createdPlant = { _id: new_plant.insertedId, ...doc, ...computePlantHealth(doc) };
    return NextResponse.json({ plant_id: new_plant.insertedId, plant: createdPlant, message: 'Successfully added a new plant' }, { status: 200 });
}

export async function GET(req: NextRequest){
    const client = clientPromise;
    const db = client.db('plant_pal')
    const url = new URL(req.url);
    const user_id =  new ObjectId (req.headers.get("user_id") || '');

    const nowMs = Date.now();
    const nickname = url.searchParams.get('nickname') || '';
    if (nickname) {
        const nicknameLower = nickname.toLowerCase();
        const plant = await db.collection('plants').findOne({ user_id, $expr: { $eq: [{ $toLower: '$nickname' }, nicknameLower] }, status: 'active' });
        if (!plant) return NextResponse.json({ message: 'Plant not found' }, { status: 404 });
        const windowStart = new Date(nowMs - getIntervalHours(plant) * 3_600_000);
        const recentLogs = await db.collection('water_logs').find(
            { plant_id: plant._id, user_id, loggedAt: { $gte: windowStart } },
            { projection: { waterMl: 1, water: 1 } }
        ).toArray();
        const windowWaterMl = recentLogs.reduce((sum, l) => sum + (typeof l.waterMl === 'number' ? l.waterMl : (typeof l.water === 'number' ? l.water : 0)), 0);
        return NextResponse.json({ plant: { ...plant, ...computePlantHealth(plant, nowMs, windowWaterMl) } }, { status: 200 });
    }

    const skip = parseInt(url.searchParams.get('skip') || '0');
    const limit = parseInt(url.searchParams.get('limit') || '10');
    if (limit > 20 || limit < 1){
        return NextResponse.json({message: 'limit should be between 1 and 20'}, {status: 400});
    }
    const plants = await db.collection("plants").find({user_id: user_id, status: 'active'}).skip(skip || 0).limit(limit || 10).toArray();
    const plantIds = plants.map((p) => p._id);
    const maxIntervalHours = plants.reduce((maxH, p) => Math.max(maxH, getIntervalHours(p)), 24);
    const earliestStart = new Date(nowMs - maxIntervalHours * 3_600_000);
    const allLogs = plantIds.length > 0
        ? await db.collection('water_logs').find(
            { user_id, plant_id: { $in: plantIds }, loggedAt: { $gte: earliestStart } },
            { projection: { plant_id: 1, waterMl: 1, water: 1, loggedAt: 1 } }
        ).toArray()
        : [];

    const enrichedPlants = plants.map((plant) => {
        const windowStartMs = nowMs - getIntervalHours(plant) * 3_600_000;
        const pidStr = plant._id.toString();
        const windowWaterMl = allLogs.reduce((sum, l) => {
            if (l.plant_id?.toString() !== pidStr) return sum;
            const loggedMs = l.loggedAt ? new Date(l.loggedAt).getTime() : 0;
            if (loggedMs < windowStartMs) return sum;
            const ml = typeof l.waterMl === 'number' ? l.waterMl : (typeof l.water === 'number' ? l.water : 0);
            return sum + ml;
        }, 0);
        return { ...plant, ...computePlantHealth(plant, nowMs, windowWaterMl) };
    });
    return NextResponse.json({plants: enrichedPlants}, {status: 200});
}

export async function PUT(req: NextRequest){
    const client = clientPromise;
    const db = client.db('plant_pal')
    const user_id = new ObjectId(req.headers.get("user_id") || '');
    const body = await req.json();
    const {plant_id, name, nickname, waterInterval, waterDuration } = body;
    if (waterInterval !== undefined && (!Number.isInteger(waterInterval) || waterInterval < 0)) {
        return NextResponse.json({ message: 'waterInterval must be a non-negative integer' }, { status: 400 });
    }
    if (waterDuration !== undefined && (!Number.isInteger(waterDuration) || waterDuration < 0)) {
        return NextResponse.json({ message: 'waterDuration must be a non-negative integer' }, { status: 400 });
    }
    if (!plant_id || !ObjectId.isValid(plant_id)) {
        return NextResponse.json({message: 'Invalid plant_id'}, {status: 400});
    }
    const updateData: Record<string, unknown> = {};
    if (name !== undefined) updateData.name = name;
    if (nickname !== undefined) updateData.nickname = nickname;
    if (waterDuration !== undefined) updateData.waterDuration = waterDuration;
    if (waterInterval !== undefined) updateData.waterInterval = waterInterval;

    if (Object.keys(updateData).length > 0) {
        const res = await db.collection("plants").updateOne({_id: new ObjectId(plant_id), user_id: new ObjectId(user_id)}, {$set: updateData});
        if (res.matchedCount === 0) {
            return NextResponse.json({message: 'Plant not found'}, {status: 404});
        }
    }
    return NextResponse.json({message: 'Successfully saved the data'}, {status: 200});

}

export async function DELETE(req: NextRequest){
    const client = clientPromise;
    const db = client.db('plant_pal')
    const user_id = new ObjectId(req.headers.get("user_id") || '');
    const body = await req.json();
    const {plant_id} = body;

    if (!plant_id || !ObjectId.isValid(plant_id)) {
        return NextResponse.json({message: 'Invalid plant_id'}, {status: 400});
    }

    const res = await db.collection("plants").updateOne({_id : new ObjectId(plant_id), user_id: new ObjectId(user_id)}, {$set: {status: 'inactive'}});
    if (res.matchedCount === 0) {
        return NextResponse.json({message: 'Plant not found'}, {status: 404});
    }
    return NextResponse.json({message: 'Successfully saved the data'}, {status: 200});

}

