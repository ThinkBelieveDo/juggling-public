"""Prints your Juggling timer, live. Needs: pip install requests websockets

Run it with your key in JUGGLING_KEY. The key needs "See your timer".
"""
import asyncio, json, os, random

import requests
import websockets

HOST = os.environ.get("JUGGLING_HOST", "api.getjuggling.com")
HEADERS = {"Authorization": "Bearer " + os.environ["JUGGLING_KEY"]}
TIMER = "time-tracks/current-active"


def get(path):
    reply = requests.get(f"https://{HOST}/api/v1/{path}", headers=HEADERS, timeout=10)
    reply.raise_for_status()
    return reply.json()


def show(timer):
    if timer["running"]:
        project = timer.get("project_name") or "no project yet"
        print("Running:", project, "since", timer["started_at"], flush=True)
    else:
        print("Not running", flush=True)


async def main():
    wait = 2
    while True:
        try:
            # A ticket works once, for 30 seconds.
            ticket = get("auth/ws-ticket?device_id=my-script")["ticket"]
            url = f"wss://{HOST}/api/v1/ws/connect?ticket={ticket}"
            async with websockets.connect(url) as live:
                # Live updates are changes only, so read the timer first.
                show(get(TIMER))
                wait = 2
                async for frame in live:
                    for line in frame.splitlines():  # can carry several updates
                        update = json.loads(line)
                        if update.get("type") == "timer_sync":
                            show(update if "running" in update else get(TIMER))
        except (OSError, websockets.WebSocketException) as problem:
            print("Reconnecting:", type(problem).__name__, flush=True)
        # The server closes each connection after about 15 minutes.
        await asyncio.sleep(wait + random.random())
        wait = min(wait * 2, 60)


asyncio.run(main())
