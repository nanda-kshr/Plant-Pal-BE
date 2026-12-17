import { NextResponse } from "next/server";
import type { NextRequest } from "next/server";
import clientPromise from "@/lib/db";
import { ObjectId } from "mongodb";
import { computePlantHealth, getWindowWaterMl, ML_PER_SECOND } from "@/lib/plant-helpers";

export async function GET(req: NextRequest){
    const client = clientPromise;
    const db = client.db('plant_pal')
    const user_id = new ObjectId(req.headers.get("user_id") || '');
    
    const url = new URL(req.url);
    const skip = parseInt(url.searchParams.get('skip') || '0');
    const limit = parseInt(url.searchParams.get('limit') || '10');
    const plant_id = url.searchParams.get('plant_id') || '';

    if (!plant_id || !ObjectId.isValid(plant_id)) return NextResponse.json({message: 'Invalid plant_id'}, {status: 400});
    if (limit > 20 || limit < 1) return NextResponse.json({message: 'limit should be between 1 and 20'}, {status: 400});

    const logs = await db.collection("water_logs").find({user_id, plant_id: new ObjectId(plant_id)}).sort({ loggedAt: -1 }).skip(skip || 0).limit(limit || 10).toArray();
    return NextResponse.json({logs}, {status: 200});
}


export async function POST(req: NextRequest){
    const client = clientPromise;
    const db = client.db('plant_pal')
    const user_id = new ObjectId(req.headers.get("user_id") || ''); 

    let body: { plant_id?: string; water?: number; waterMl?: number; wateredAt?: string };
    try {
        body = await req.json();
    } catch {
        return NextResponse.json({message: 'Invalid JSON body'}, {status: 400});
    }
    const { plant_id, water, waterMl: rawWaterMl, wateredAt } = body;

    if (wateredAt === undefined || wateredAt === null) {
        return NextResponse.json({message: 'all data are required'}, {status: 400});
    }
    if (!plant_id || !ObjectId.isValid(plant_id)) return NextResponse.json({message: 'Invalid plant_id'}, {status: 400});

    const hasWaterMl = typeof rawWaterMl === "number" && Number.isFinite(rawWaterMl) && rawWaterMl >= 0;
    const hasWater = typeof water === "number" && Number.isFinite(water) && water >= 0;
    if (!hasWaterMl && !hasWater) {
        return NextResponse.json({message: 'water or waterMl must be a non-negative number'}, {status: 400});
    }

    const waterMl = hasWaterMl ? rawWaterMl : Number(water) * ML_PER_SECOND;
    const durationSeconds = hasWater ? Number(water) : Math.round(waterMl / ML_PER_SECOND);
    
    const plantObjectId = new ObjectId(plant_id);
    const exists = await db.collection("plants").findOne({_id: plantObjectId, user_id, status: 'active'});
    if (!exists) return NextResponse.json({message: 'Plant does not owned by the user'}, {status: 400});

    const now = new Date();
    const logDoc = {
        plant_id: plantObjectId,
        user_id,
        water: waterMl,
        waterMl,
        durationSeconds,
        wateredAt,
        loggedAt: now
    };
    const logInsert = await db.collection("water_logs").insertOne(logDoc);

    const updatedPlantSnapshot = { ...exists, lastWater: waterMl, lastWaterMl: waterMl, wateredAt };
    const windowWaterMl = await getWindowWaterMl(db, updatedPlantSnapshot, plantObjectId, user_id, now.getTime());
    const health = computePlantHealth(updatedPlantSnapshot, now.getTime(), windowWaterMl);

    await db.collection("plants").updateOne(
        { _id: plantObjectId, user_id },
        { $set: { lastWater: waterMl, lastWaterMl: waterMl, wateredAt, ...health } }
    );
    await db.collection("water_logs").updateOne(
        { _id: logInsert.insertedId },
        { $set: { healthScore: health.healthScore, healthStatus: health.healthStatus } }
    );

    return NextResponse.json({message: 'Successfully saved the data', waterMl, durationSeconds, ...health}, {status: 200});
}