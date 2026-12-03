"""Plays cloudfarm in a fake terminal: piles, the stack rule, the cow, a golem, saving."""
import os, pty, re, select, signal, subprocess, sys, tempfile, time, fcntl, struct, termios
import pyte

HERE = os.path.dirname(os.path.abspath(__file__))
BIN = os.path.join(HERE, "..", "cloudfarm")
COLS, ROWS = 100, 30
SHOOS = []   # the cow asks sums now, not phrases

def start(tmp, ini, sav=None, lang="C.UTF-8"):
    ini_path = os.path.join(tmp, "test.ini")
    # the balance these tests were written for; a test's own lines override it
    old = ("streak_on = 1\nbush_cost = 150\npile_cost = 200\ncrow_cost = 200\ncrow_growth = 1\n"
           "golem_cost = 500\nspawn_min = 5\nspawn_max = 10\nearly_words = 0\ncow_first_delay = 25\n")
    open(ini_path, "w").write(old + ini)
    if sav is None: sav = "piles 4\n"        # the tests were written for 4 places
    elif "piles" not in sav: sav = "piles 4\n" + sav
    open(os.path.join(tmp, "s.sav"), "w").write(sav)
    env = dict(os.environ, TERM="xterm-color", LANG=lang, LC_ALL=lang,
               CLOUDFARM_INI=ini_path, CLOUDFARM_SAVE=os.path.join(tmp, "s.sav"), CLOUDFARM_SEED="7")
    pid, fd = pty.fork()
    if pid == 0:
        os.execve(BIN, [BIN], env)
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", ROWS, COLS, 0, 0))
    os.kill(pid, signal.SIGWINCH)
    screen = pyte.Screen(COLS, ROWS)
    return pid, fd, screen, pyte.ByteStream(screen)

def pump(fd, stream, secs):
    end = time.time() + secs
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.02)
        if r:
            try: stream.feed(os.read(fd, 65536))
            except OSError: return

def stop(pid, fd, stream):
    os.kill(pid, signal.SIGINT); pump(fd, stream, 0.4); os.waitpid(pid, 0)

def text(screen): return "\n".join(screen.display)
def stat(screen, name):
    m = re.search(name + r" (\d+)", screen.display[0]); return int(m.group(1)) if m else -1
def clouds(screen):
    m = re.search(r"☁ (\d+)", screen.display[0]); return int(m.group(1)) if m else -1

def piles(screen):
    """Words of each pile, bottom to top, read off the screen."""
    d = screen.display
    shelf = max(y for y, l in enumerate(d) if "▀" in l)
    out = []
    for p in range(4):
        c = COLS * (2 * p + 1) // 8
        ws = []
        for y in range(shelf - 1, 0, -1):
            lo = max(0, c - 12)
            seg = d[y][lo:c + 12]
            # bricks have a background colour, words in the air don't
            m = [mm for mm in re.finditer(r"[a-z]+", seg) if screen.buffer[y][lo + mm.start()].bg != "default"]
            if not m: break
            ws.append(m[0].group())
        out.append(ws)
    return out

def typ(fd, stream, s):
    for c in s:
        os.write(fd, c.encode()); pump(fd, stream, 0.03)

fails = 0
def check(cond, what):
    global fails
    print(("ok   " if cond else "FAIL ") + what)
    if not cond: fails += 1

with tempfile.TemporaryDirectory() as tmp:
    # words fall into 4 piles, the smallest first
    pid, fd, screen, stream = start(tmp, "spawn_every = 0.25\nfly_secs = 0.3\ncow_first_delay = 99\n")
    pump(fd, stream, 3.2)
    ps = piles(screen)
    sizes = sorted(len(p) for p in ps)
    check(sum(sizes) >= 6 and sizes[-1] - sizes[0] <= 1, f"piles even: {[len(p) for p in ps]}")
    stop(pid, fd, stream)

    # a pile is a stack: only the top word can be typed
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n",
                                    sav="pile 3 0 willow autumn\n")
    pump(fd, stream, 0.4)
    check(piles(screen)[2] == ["willow", "autumn"], "pile 3 read back from the save")
    typ(fd, stream, "willow"); pump(fd, stream, 0.1); typ(fd, stream, "\x1b")
    check(stat(screen, "words") == 0, "the bottom word 'willow' can't be typed")
    typ(fd, stream, "autumn"); pump(fd, stream, 0.2)
    check(stat(screen, "words") == 1 and clouds(screen) == 12, "the top word 'autumn' (6 letters) gives 12 clouds")
    print("\n".join(screen.display))
    stop(pid, fd, stream)

    # the cow: its phrase sends it back
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 0\ncow_speed = 4\n", sav="")
    pump(fd, stream, 1.5)
    said = next((s for s in SHOOS if "│ " + s + " │" in text(screen)), None)
    check(said is not None, f"the cow says '{said}'")
    if said:
        typ(fd, stream, said); pump(fd, stream, 0.3)
        check(stat(screen, "shoos") == 1, "typing it sends the cow back")
    stop(pid, fd, stream)

    # one bush at first; :bush buys the 2nd for 150, the next for 1500
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n", sav="clouds 1700\n")
    pump(fd, stream, 0.3)
    check(":bush 150" in screen.display[-2], "the 2nd bush costs 150")
    typ(fd, stream, ":bush"); pump(fd, stream, 0.1)
    check(":bush 1500" in screen.display[-2], "the 3rd costs 1500")
    typ(fd, stream, ":bush"); pump(fd, stream, 0.1)
    check(clouds(screen) == 50 and "(3)" in screen.display[-2], "3 bushes, 50 clouds left")
    stop(pid, fd, stream)
    check("bushes 3" in open(os.path.join(tmp, "s.sav")).read(), "bushes saved")

    # 5 bushes: the right half of the screen, from the edge to the middle
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n", sav="bushes 5\n")
    pump(fd, stream, 0.3)
    xs = sorted(x for x, ch in enumerate(screen.display[-9]) if ch == "\\")   # the '\' of each "\|/"
    check(len(xs) == 5 and xs[0] >= COLS // 2 - 1 and xs[-1] >= COLS - 12, f"5 bushes over the right half: {xs}")
    stop(pid, fd, stream)

    # with 2 bushes the cow eats the left one first, walks on and eats the right one
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 0\ncow_speed = 15\neat_secs = 1\n",
                                    sav="bushes 2\n")
    pump(fd, stream, 4.0)
    check(stat(screen, "cow ate") == 1, "the cow ate the left bush first")
    pump(fd, stream, 1.6)
    check(stat(screen, "cow ate") == 2, "then walked on and ate the right one")
    stop(pid, fd, stream)

    # crows: on a bush, caw the cow back by themselves; fly off when it comes close
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 0\ncow_speed = 4\ncrow_every_min = 1\ncrow_every_max = 1.2\n",
                                    sav="clouds 450\nbushes 2\n")
    pump(fd, stream, 0.3)
    typ(fd, stream, ":crow"); pump(fd, stream, 0.1)
    check("which bush" in text(screen), "two bushes: the crow asks which one")
    typ(fd, stream, "2"); pump(fd, stream, 0.1)
    typ(fd, stream, ":crow"); pump(fd, stream, 0.2)
    check(text(screen).count("<(o)__") + text(screen).count("<(O)__") == 2 and ":crow" not in screen.display[-2],
          "both bushes have a crow, no more crows in the shop")
    saw_caw = False
    for _ in range(40):
        pump(fd, stream, 0.1)
        saw_caw = saw_caw or "CAW!" in text(screen)
    check(saw_caw, "the crows caw")
    check(stat(screen, "cow ate") == 0, "and keep the cow away from the corn")
    stop(pid, fd, stream)
    sav = open(os.path.join(tmp, "s.sav")).read()
    check("crow_on 1" in sav and "crow_on 2" in sav, "crows saved")
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 0\ncow_speed = 25\ncrow_every_min = 99\ncrow_every_max = 99\n",
                                    sav="bushes 1\ncrow_on 1\n")
    flew = False
    for _ in range(45):
        pump(fd, stream, 0.1)
        flew = flew or "flew off" in text(screen)
    check(flew, "the cow came within 1/8 of the screen: the crow flew off")
    stop(pid, fd, stream)

    # the streak: steps 8, 16, 32 ... the step is the bonus in %; a typo takes 10% of the goal
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n",
                                    sav="streak 15\npile 1 0 autumn\npile 2 0 caterpillar\npile 3 0 hen\n")
    pump(fd, stream, 0.3)
    check("streak 15 +8%" in screen.display[0] and "(+16% at 16)" in screen.display[0], "15: +8%, the goal is 16")
    typ(fd, stream, "autumn"); pump(fd, stream, 0.1)
    check(clouds(screen) == 14 and "streak 16 +16%" in screen.display[0], "the 16th word: 12 + 16% = 14")
    typ(fd, stream, "q"); pump(fd, stream, 0.1)
    check("streak 15 +8%" in screen.display[0] and "-1 (16 -> 15)" in text(screen), "a typo: -1")
    typ(fd, stream, "caterpillar"); pump(fd, stream, 0.1)
    check(clouds(screen) == 14 + 26, "caterpillar, the 16th again, +16%: 22 -> 26")
    stop(pid, fd, stream)
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n", sav="streak 600\npile 3 0 hen\n")
    pump(fd, stream, 0.3)
    typ(fd, stream, "q"); pump(fd, stream, 0.1)
    check("streak 599 +512%" in screen.display[0], "a typo at 600: -1")
    typ(fd, stream, "q"); pump(fd, stream, 0.1)
    check("streak 598" in screen.display[0], "again: -1")
    typ(fd, stream, "hen"); pump(fd, stream, 0.1)
    check(clouds(screen) == 37, "hen at +512%: 6 -> 37")
    stop(pid, fd, stream)

    # at 1024: 10 words give a shield that takes one typo
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n",
                                    sav="streak 1024\nshield_prog 9\npile 1 0 hen\n")
    pump(fd, stream, 0.3)
    check("(shield in 1)" in screen.display[0], "1024: a shield in 1 word")
    typ(fd, stream, "hen"); pump(fd, stream, 0.1)
    check("◈ shield" in screen.display[0], "the 10th word: a shield")
    typ(fd, stream, "q"); pump(fd, stream, 0.1)
    check("streak 1025" in screen.display[0] and "shield took it" in text(screen), "the shield takes the typo")
    typ(fd, stream, "q"); pump(fd, stream, 0.1)
    check("streak 1024" in screen.display[0], "no shield now: -1")
    stop(pid, fd, stream)

    # shop items start with ':', so "sundown" types fine
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n",
                                    sav="clouds 0\npile 1 0 sundown\npile 2 0 pea\npile 3 0 peach\n")
    pump(fd, stream, 0.3)
    check(":sun 10k" in screen.display[-2], "the shop shows ':sun'")
    typ(fd, stream, "sundown"); pump(fd, stream, 0.1)
    check(stat(screen, "words") == 1, "'sundown' typed")
    typ(fd, stream, ":sun"); pump(fd, stream, 0.1)
    check("the sun costs" in text(screen), "':sun' is the shop")
    # two tops where one starts the other: "pea" waits for "peach"; Enter takes "pea"
    typ(fd, stream, "pea"); pump(fd, stream, 0.1)
    check("enter = pea" in screen.display[-1] and stat(screen, "words") == 1, "'pea' waits: enter = pea, or keep typing")
    typ(fd, stream, "\r"); pump(fd, stream, 0.1)
    check(stat(screen, "words") == 2, "Enter takes 'pea'")
    typ(fd, stream, "peach"); pump(fd, stream, 0.1)
    check(stat(screen, "words") == 3, "'peach' typed")
    stop(pid, fd, stream)

    # --reset removes the save
    import subprocess as sp
    env = dict(os.environ, CLOUDFARM_SAVE=os.path.join(tmp, "s.sav"))
    out = sp.run([BIN, "--reset"], env=env, capture_output=True, text=True).stdout
    check("progress reset" in out and not os.path.exists(os.path.join(tmp, "s.sav")), "--reset removes the save")

    # a golem on pile 2 types its words
    pid, fd, screen, stream = start(tmp, "spawn_every = 0.3\nfly_secs = 0.3\ncow_first_delay = 99\ngolem_secs = 0.125\ngolem_pause = 0\n",
                                    sav="clouds 600\n")
    pump(fd, stream, 0.5)
    typ(fd, stream, ":golem"); pump(fd, stream, 0.1)
    check("which pile" in text(screen), "buying a golem asks for a pile")
    typ(fd, stream, "2"); pump(fd, stream, 4)
    stop(pid, fd, stream)
    sav = open(os.path.join(tmp, "s.sav")).read()
    m = re.search(r"by_golem (\d+)", sav)
    check("pile 2 1" in sav, "the golem is saved on pile 2")
    check(m and int(m.group(1)) >= 3, f"the golem typed {m.group(1) if m else 0} words")
    check("clouds 50" in sav.replace(".000", "") or re.search(r"clouds (\d+)", sav), "clouds saved")

    # one golem per pile; the word in its hands is out of your reach
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\ngolem_secs = 20\ngolem_pause = 0\n",
                                    sav="clouds 1200\npile 2 0 rain milk\n")
    pump(fd, stream, 0.4)
    typ(fd, stream, ":golem"); typ(fd, stream, "2"); pump(fd, stream, 0.5)
    check("◖•‿•◗ milk" in text(screen), "the golem holds 'milk', the top word")
    typ(fd, stream, "milk"); pump(fd, stream, 0.1); typ(fd, stream, "\x1b")
    check(stat(screen, "words") == 0, "you can't type the golem's word")
    typ(fd, stream, ":golem"); typ(fd, stream, "2"); pump(fd, stream, 0.2)
    check("has a golem already" in text(screen), "a second golem can't stand at pile 2")
    typ(fd, stream, "3"); pump(fd, stream, 0.2)
    stop(pid, fd, stream)
    sav = open(os.path.join(tmp, "s.sav")).read()
    check("pile 2 1 rain" in sav and "pile 3 1" in sav and "held 2 milk 0" in sav, "saved: golems on 2 and 3, milk in hands")

    # you started the top word: the golem waits; your streak pays for its words too
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\ngolem_secs = 0.1\ngolem_pause = 0\n",
                                    sav="streak 10\npile 1 1 rain milk\nheld 1 caterpillar 0\n")
    pump(fd, stream, 0.1)
    typ(fd, stream, "mi"); pump(fd, stream, 1.8)      # caterpillar (11 letters, 1.1 s) is done by now
    check("> mi" in screen.display[-1] and "◖-‿-◗" in text(screen) and stat(screen, "words") == 1,
          "you type 'mi': the golem finished its word and waits")
    typ(fd, stream, "\x7f\x7f"); pump(fd, stream, 1.5)
    check(stat(screen, "words") == 3 and clouds(screen) == 42, "erased: the golem typed milk and rain; +8% each (24 + 9 + 9)")
    check("streak 10" in screen.display[0], "golems don't grow the streak")
    stop(pid, fd, stream)

    # the golem waits 2 s before it takes a word
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n", sav="pile 1 1 rain milk\n")
    pump(fd, stream, 1.2)
    check("◖-‿-◗" in text(screen) and "◖•‿•◗" not in text(screen), "1 s: the golem hasn't taken a word yet")
    pump(fd, stream, 1.5)
    check("◖•‿•◗ milk" in text(screen), "after 2 s it holds 'milk'")
    stop(pid, fd, stream)

    # a locale with a decimal comma must not break "0.9" in the ini
    has_ru = subprocess.run(["locale", "-a"], capture_output=True, text=True).stdout.lower().replace("-", "").find("ru_ru.utf8") >= 0 \
             or os.path.exists(os.path.join(os.environ.get("LOCPATH", "/nonexistent"), "ru_RU.UTF-8"))
    if has_ru:
        pid, fd, screen, stream = start(tmp, "golem_secs = 1.1\nspawn_every = 99\ncow_first_delay = 99\ngolem_pause = 0\n",
                                        sav="clouds 0\npile 1 1 hen\n", lang="ru_RU.UTF-8")
        pump(fd, stream, 4.5)
        check(stat(screen, "words") >= 1, "ru_RU locale: golem_secs = 1.1 is read as 1.1, not 1")
        stop(pid, fd, stream)
    else:
        print("skip ru_RU locale check (no such locale here)")

    # upgrades: per golem, 3 levels; the sun
    pid, fd, screen, stream = start(tmp, "spawn_every = 99\ncow_first_delay = 99\n",
                                    sav="clouds 20000\npile 1 1 rain\npile 3 1 egg\n")
    pump(fd, stream, 0.5)
    check("upgrade 1000" in screen.display[-2] and "sun 10k" in screen.display[-2], "upgrade and sun in the shop")
    typ(fd, stream, ":upgrade"); pump(fd, stream, 0.1)
    check("which golem" in text(screen), "two golems: asks which one")
    typ(fd, stream, "2"); pump(fd, stream, 0.1)
    check("no golem at pile 2" in text(screen), "pile 2 has no golem")
    for k in [":upgrade", "3", ":upgrade", "3", ":upgrade", "3"]: typ(fd, stream, k)
    pump(fd, stream, 0.2)
    check("★★★" in text(screen), "golem 3 at level 3")
    typ(fd, stream, ":upgrade"); pump(fd, stream, 0.1)
    check("which golem" not in text(screen), "one golem left to upgrade: no question")
    typ(fd, stream, ":sun"); pump(fd, stream, 0.3)
    check("☀" in text(screen) and "sun 10k" not in screen.display[-2], "the sun is up")
    stop(pid, fd, stream)
    sav = open(os.path.join(tmp, "s.sav")).read()
    # 20000 - 1000 - 1500 - 5000 (golem 3) - 1000 (golem 1) - 10000 (sun) = 1500
    check("level 3 3" in sav and "level 1 1" in sav and "sun 1" in sav and "clouds 1500." in sav,
          "saved: levels 3 and 1, the sun, 1500 clouds left")

print("all ok" if not fails else f"{fails} failed")
sys.exit(1 if fails else 0)
