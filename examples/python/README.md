# Follow your timer from Python

`juggling_timer.py` prints whether your Juggling timer is running and updates as it
starts and stops, over the API's live connection (with a slow check as a safety net).

```sh
pip install requests websockets
JUGGLING_KEY=jgl_... python juggling_timer.py
```

The key needs **See your timer**. Make one in Juggling under Settings → API keys.
The calls it uses are described at [getjuggling.com/docs/api](https://getjuggling.com/docs/api).
