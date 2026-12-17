import { NextResponse } from "next/server";
import type { NextRequest } from "next/server";
import clientPromise from "@/lib/db";
import { ObjectId } from "mongodb";

export async function GET(req: NextRequest) {
    const client = clientPromise;
    const db = client.db("plant_pal");
    const userIdHeader = req.headers.get("user_id") || "";
    if (!ObjectId.isValid(userIdHeader)) {
        return NextResponse.json({ message: "Invalid user_id" }, { status: 400 });
    }
    const user_id = new ObjectId(userIdHeader);

    const url = new URL(req.url);
    const plant_id = url.searchParams.get("plant_id") || "";
    if (!plant_id || !ObjectId.isValid(plant_id)) {
        return NextResponse.json({ message: "Invalid plant_id" }, { status: 400 });
    }

    const plant = await db.collection("plants").findOne(
        { _id: new ObjectId(plant_id), user_id, status: "active" },
        { projection: { waterNow: 1, waterNowDuration: 1, waterNowRequestedAt: 1 } }
    );
    if (!plant) {
        return NextResponse.json({ message: "Plant not found" }, { status: 404 });
    }

    return NextResponse.json(
        {
            plant_id,
            waterNow: Boolean(plant.waterNow),
            duration: plant.waterNowDuration ?? null,
            requestedAt: plant.waterNowRequestedAt ? new Date(plant.waterNowRequestedAt).toISOString() : null,
        },
        { status: 200 }
    );
}

export async function POST(req: NextRequest) {
    const client = clientPromise;
    const db = client.db("plant_pal");
    const userIdHeader = req.headers.get("user_id") || "";
    if (!ObjectId.isValid(userIdHeader)) {
        return NextResponse.json({ message: "Invalid user_id" }, { status: 400 });
    }
    const user_id = new ObjectId(userIdHeader);

    let body: { plant_id?: string; duration?: number };
    try {
        body = await req.json();
    } catch {
        return NextResponse.json({ message: "Invalid JSON body" }, { status: 400 });
    }

    const { plant_id, duration } = body || {};
    if (!plant_id || !ObjectId.isValid(plant_id)) {
        return NextResponse.json({ message: "Invalid plant_id" }, { status: 400 });
    }

    if (duration !== undefined && (!Number.isInteger(duration) || duration <= 0 || duration > 600)) {
        return NextResponse.json({ message: "duration must be an integer between 1 and 600 seconds" }, { status: 400 });
    }

    const plant = await db.collection("plants").findOne(
        { _id: new ObjectId(plant_id), user_id, status: "active" },
        { projection: { waterDuration: 1 } }
    );
    if (!plant) {
        return NextResponse.json({ message: "Plant not found" }, { status: 404 });
    }

    const effectiveDuration = duration ?? (typeof plant.waterDuration === "number" && plant.waterDuration > 0 ? plant.waterDuration : 5);
    const now = new Date();

    await db.collection("plants").updateOne(
        { _id: new ObjectId(plant_id), user_id, status: "active" },
        { $set: { waterNow: true, waterNowDuration: effectiveDuration, waterNowRequestedAt: now } }
    );

    return NextResponse.json(
        { message: "Manual watering queued", duration: effectiveDuration, requestedAt: now.toISOString() },
        { status: 200 }
    );
}

export async function DELETE(req: NextRequest) {
    const client = clientPromise;
    const db = client.db("plant_pal");
    const userIdHeader = req.headers.get("user_id") || "";
    if (!ObjectId.isValid(userIdHeader)) {
        return NextResponse.json({ message: "Invalid user_id" }, { status: 400 });
    }
    const user_id = new ObjectId(userIdHeader);

    const url = new URL(req.url);
    let plant_id = url.searchParams.get("plant_id") || "";
    if (!plant_id) {
        try {
            const body = await req.json();
            plant_id = body?.plant_id || "";
        } catch {
            // empty body is fine when plant_id is in query params
        }
    }
    if (!plant_id || !ObjectId.isValid(plant_id)) {
        return NextResponse.json({ message: "Invalid plant_id" }, { status: 400 });
    }

    const res = await db.collection("plants").updateOne(
        { _id: new ObjectId(plant_id), user_id, status: "active" },
        { $set: { waterNow: false } }
    );
    if (res.matchedCount === 0) {
        return NextResponse.json({ message: "Plant not found" }, { status: 404 });
    }

    return NextResponse.json({ message: "Manual watering cleared" }, { status: 200 });
}
