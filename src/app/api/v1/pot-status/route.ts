import { NextResponse } from "next/server";
import type { NextRequest } from "next/server";
import clientPromise from "@/lib/db";
import { ObjectId } from "mongodb";

const CONNECTED_THRESHOLD_MS = 90_000; // 90s (3x the 30s ESP8266 poll interval)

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
        { projection: { lastSeenAt: 1 } }
    );
    if (!plant) {
        return NextResponse.json({ message: "Plant not found" }, { status: 404 });
    }

    const lastSeenAt: Date | null = plant.lastSeenAt ? new Date(plant.lastSeenAt) : null;
    const connected = lastSeenAt !== null && Date.now() - lastSeenAt.getTime() <= CONNECTED_THRESHOLD_MS;

    return NextResponse.json(
        {
            plant_id,
            connected,
            lastSeenAt: lastSeenAt ? lastSeenAt.toISOString() : null,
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

    let body: { plant_id?: string };
    try {
        body = await req.json();
    } catch {
        return NextResponse.json({ message: "Invalid JSON body" }, { status: 400 });
    }

    const { plant_id } = body || {};
    if (!plant_id || !ObjectId.isValid(plant_id)) {
        return NextResponse.json({ message: "Invalid plant_id" }, { status: 400 });
    }

    const now = new Date();
    const res = await db.collection("plants").updateOne(
        { _id: new ObjectId(plant_id), user_id, status: "active" },
        { $set: { lastSeenAt: now } }
    );

    if (res.matchedCount === 0) {
        return NextResponse.json({ message: "Plant not found" }, { status: 404 });
    }

    return NextResponse.json(
        { message: "Pot heartbeat recorded", lastSeenAt: now.toISOString() },
        { status: 200 }
    );
}
