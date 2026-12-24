#!/usr/bin/env python3
"""Checks the Apps panel with a mouse and a keyboard, against real streams. Shows nothing on screen."""
import json
import os
import subprocess
import sys
import time

from rig import BUILD, Session, tone, wait

# A plain square is enough to see that the app's own icon is the one on screen.
ICON = '<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64"><rect width="64" height="64" fill="#ff00ff"/></svg>'

s = Session(1024)
s.use_pretend_screen()
try:
    data = s.env["XDG_DATA_HOME"]
    os.makedirs(data + "/icons/hicolor/scalable/apps")
    os.makedirs(data + "/applications")
    with open(data + "/icons/hicolor/scalable/apps/music-client.svg", "w") as f:
        f.write(ICON)
    with open(data + "/applications/com.example.Music.desktop", "w") as f:
        f.write("[Desktop Entry]\nType=Application\nName=Music\nExec=env A=1 /opt/music/music %U\nIcon=music-client\n")
    s.make_device("test.speakers", "Audio/Sink", "FL,FR")
    tone(s.dir + "/tone.wav", [440, 550], 120, 0.02)
    s.start_daemon()
    s.ctl("remember", "chat", "v3")
    for name, title in (("Music", "Song"), ("Browser", "Tab one"), ("Browser", "Tab two"), ("Zither", "Concert")):
        s.spawn("pw-play", "-P", json.dumps({"application.name": name, "application.process.binary": name.lower(), "media.name": title, "node.name": title}), s.dir + "/tone.wav")
    wait(lambda: len(s.ctl("apps").splitlines()) == 4, "the streams did not appear")
    with open(s.dir + "/window.log", "w+") as log:
        r = subprocess.run([BUILD + "/apps-window-test", *sys.argv[1:]], env=s.env, stdout=log, stderr=log, timeout=100)
        log.seek(0)
        text = log.read()
    print(text)
    # A mistake in the window's own code shows up as a warning there.
    clean = not any(sign in text for sign in ("TypeError", "ReferenceError", "Unable to assign", "Binding loop"))
    print("ok    no errors inside the window" if clean else "FAIL  errors inside the window")
    time.sleep(0.2)
finally:
    s.close()
sys.exit(r.returncode or not clean)
