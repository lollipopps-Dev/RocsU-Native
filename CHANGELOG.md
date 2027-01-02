# What's new in RocsU Native

Made by **Lollipopps-Dev**.

The newest version is at the top. When a new version is added here and all tests pass, GitHub publishes it by itself.
Heading format: `## version (build number)`. The build number goes up by one every time.

## 0.0.15-f (build 46)

**A small repair for the sound. Everything new from 0.0.15-e is in it, too: please read its list below.**

**You do not need to build your games again** if you built them with 0.0.14-i or newer.

- **All games, sound that plays from a stream:** a game can tell the sound chip to count the place in a sound from another point. If the next piece of sound began right after that, RocsU told the game a wrong place. A game that asks for it could then play a wrong piece of music or speech for a moment. We do not know if you have ever heard it: one of our own tests found it, by chance

**Tested:** on Linux, also with an emulated ARM64 processor. A new check found the mistake in the old version, and passes now. All older tests pass, too.
**Not tested:** a real device, and the real games.

## 0.0.15-e (build 45)

**The GamePad's picture can be on the second screen. Smooth motion rests when a game is not steady, and each game remembers its own setting. The Wind Waker HD needs much less work for each picture. And many repairs that need your eyes.**

**You do not need to build your games again** if you built them with 0.0.14-i or newer.

- **The GamePad's picture on the second screen (new, off at the start):** open the menu with the Back button, go to the page "Display", and change **"Other screen in this game"** to "The GamePad's picture". You can touch it, like on a Wii U. Each game remembers its own choice. It costs a little battery. While this is on, open the menu with the Back button
- **The Wind Waker HD, the jittery intro:** two changes. First, RocsU now needs much less work to read what the game wants drawn. In our own test with 6,000 drawings, 1,000 of them took 1.2 thousandths of a second; before, 7.5. Your log has moments with that many. Second, Smooth motion now rests when the game itself is not steady, because then it made things look worse
- **The Wind Waker HD, glitching rocks:** where RocsU cannot tell how something moved, Smooth motion mixed two pictures into a smear. Now such a place stays sharp
- **Minecraft: Story Mode at 30:** the game is made for 30. Smooth motion should have shown 60, but there was only one switch for all games, so turning it off in one game turned it off in all. Now **each game has its own, and it is on again everywhere** after this update
- **Minecraft: Story Mode, blurry clothes and blocks:** your hint about the T31 driver helped. The game asks for sharp points, and at the same time for a filter for slanted surfaces. The T31 driver keeps the points sharp then. The Thor's own driver seems to blur them. RocsU no longer asks for that filter with sharp points, so both should look the same
- **Minecraft: Story Mode, black at the start:** the game itself needs most of that time to load, and we have not made that faster. New: in its first minute, if a game shows only black for more than a second, a small "The game is loading" sign says that it is not stuck
- **SUPER MARIO 3D WORLD, the lights:** in your video, each glow misses one of its two triangles. We found three things that can cause this and repaired all three: points that lie behind the end of their list, lists of numbers that were cut off too early, and squares in shapes that the chip calculates. We do **not** know for sure that this was the reason
- **LEGO City, errors in the city after loading:** the game puts new parts of the city where old drawings were. RocsU now notices more of these changes, and copies pictures much faster, without waiting for the graphics chip so often. We could not make the errors happen ourselves, so we do **not** know if they are gone
- **LEGO City, the loading icon:** **not** moved yet. The game draws it itself, and RocsU has to know which of its hundreds of drawings it is. The log can tell now: please open the menu once **while the icon is there**, and once when it is gone, and then share the log
- **The screen that turned around:** RocsU let Android turn the game when the device is tilted. Now a game stays the way it is

**Tested:** on Linux, also with an emulated ARM64 processor: pictures in two windows at the same time, also when the windows go away and come back; pictures in between, also with things that nobody can follow; the new reading of textures against the old one and against two other projects; and all older tests. The app in an Android emulator with a second screen: all 180 pictures of our test program went to both screens, also the menu and the loading sign.
**Not tested:** a real device, and the real games. That emulator counts game pictures but shows them black, and its second screen cannot be touched. So how the GamePad's picture looks, and touching it, are not tested.

## 0.0.15-d (build 44)

**The Wind Waker HD and Minecraft: Story Mode can look like 60 pictures a second: new "Smooth motion". The see-through pipe in SUPER MARIO 3D WORLD gets its missing part. And LEGO City should stop less when it loads.**

**You do not need to build your games again** if you built them with 0.0.14-i or newer.

- **Smooth motion (new, on by default):** The Wind Waker HD and Minecraft: Story Mode are made for 30 pictures a second. The game itself counts on that, so making the game itself run at 60 would most likely make everything happen twice as fast. Instead, RocsU now makes one more picture between every two of the game, so that the screen shows 60. The number in the corner says both, for example "60 (30 by the game)". **Please know:** the buttons still react as at 30, and the picture comes a little later (about one 60th of a second). Around things that move very fast, you may see small mistakes. You can turn it off: Back button, then "Smooth motion". It does nothing in games that already run at 60
- **The Wind Waker HD:** two kinds of drawings that RocsU left out are drawn now: pictures that the game reads in another form than it drew them, and things that are moved a little away from the surface they lie on
- **SUPER MARIO 3D WORLD, the pipe:** the game lets the graphics chip calculate shapes and keep them for later ("stream out"). RocsU left that out until now, so some things were drawn with old or empty shapes. Now RocsU does it. We think that this is what the pipe needs, but we have not seen it ourselves
- **SUPER MARIO 3D WORLD, the short flash:** we have **not** found the reason. The missing shapes may be part of it
- **LEGO City, the start of cutscenes:** LEGO City copies memory thousands of times for one picture, and during every copy the other two processor cores had to wait. Now they go on. In our own test, the waiting fell to about a third. We think that this is the stop of 0.16 seconds in your log. If not, the log now names the functions that took the time
- **LEGO City, things that appear late:** the first time that something new is on screen, the graphics driver needs a moment to get it ready, about 0.06 seconds for each. One more helper does this now, and they hurry while something is missing. The first time can still be visible. RocsU remembers it, so the next time should be fine
- **LEGO City, "Save in progress":** the game draws this message itself, and we have found no mistake in its place. We cannot say for sure that it is the same on a Wii U
- **Minecraft: Story Mode, blurry clothes and blocks:** **not** repaired. The game asks for sharp textures, and RocsU reads them that way, so we do not know yet where the blur comes from

**Tested:** on Linux, also with an emulated ARM64 processor: made pictures compared with the right ones for slow, fast and turning things; stream out and the other new drawings compared with pictures that we calculated separately; the copies with three cores; and all older tests. The app starts and shows the new choice in an Android emulator, but that emulator does not show game pictures, so Smooth motion is not tested inside the app.
**Not tested:** a real device, and the real games. How much battery Smooth motion costs on the Thor is not measured.

## 0.0.15-c (build 43)

**The Wind Waker HD gets a keyboard, which is where it stopped. SUPER MARIO 3D WORLD gets smoother light. And loading files should hold up games less.**

**You do not need to build your games again** if you built them with 0.0.14-i or newer.

- **The Wind Waker HD:** it stopped after 2 seconds, because it gets the Wii U's on-screen keyboard ready at the start (for your name, for example). RocsU has one now: when a game wants a text, a box opens on top of the game, and you type with Android's own keyboard. **OK** sends the text, **Cancel** or the Back button tells the game that you do not want to
- **SUPER MARIO 3D WORLD, wrong light:** the game keeps small tables that say how bright things are. The Thor's graphics chip cannot blend the numbers in them, so light came in hard steps. RocsU now gives the chip a form of these tables that it can blend. This should help with the light. We do not know yet why the see-through tube looks bad
- **SUPER MARIO 3D WORLD, black for a moment:** when something new appears, RocsU leaves it out until it is ready, so that the game does not stop. It did this to some effects that cover the whole picture, too. Now such effects are never left out. This is the most likely reason for the black picture, but we have not seen it ourselves
- **All games, short stops while loading:** while a game read a large piece of a file, everything on the same processor core had to wait, in one log for 374 thousandths of a second. Now helpers read it, and the rest of the game goes on. This should help LEGO City and the start of SUPER MARIO 3D WORLD
- **All games, slow starts after an update:** RocsU remembers the shaders (small programs of the graphics chip) of your last runs, so that they do not hold up the game again. Nearly every update threw these notes away by mistake. Now they stay. The notes from 0.0.15-b still work
- **LEGO City, "Save in progress":** as far as we can tell, this is the game's own message. RocsU does not draw it
- **Minecraft: Story Mode:** the blurry clothes and the low speed are **not** repaired yet

**Tested:** on Linux, also with an emulated ARM64 processor: the keyboard and the file helpers with our own test program, a picture with blended 32 bit numbers compared with one that we calculated separately, and all older tests. The box for typing in an Android emulator: typing, OK, Cancel. That emulator has no on-screen keyboard, so how Android's keyboard looks under the box is not tested.
**Not tested:** a real device, and the real games. The Wind Waker HD can stop at the next missing thing. Please send the logs after trying.

## 0.0.15-b (build 42)

**Logs have the name of their game now. The Wind Waker HD has every system function that was missing from its list. And LEGO City should stop less for loading files.**

**You do not need to build your games again** if you built them with 0.0.14-i or newer.

- **Logs:** a saved or shared log is now called, for example, `LEGO CITY Undercover.txt`, not a time and a date. It only holds what happened with that game, and facts about your device. The time is in the first lines. If there is a log from an earlier time that RocsU was open, it is kept as "(older)", one for each game
- **The Wind Waker HD:** your log named 23 missing system functions (small services of the Wii U that a game calls). All exist now, so RocsU lets you run it for the first time. One of them, which opens the console's list of users, stops the game and says so
- **LEGO City, short stops of picture and sound:** while one part of the game read a file, all other parts had to wait, up to 24 thousandths of a second. Now they go on. Finding a file in a large folder of a .wua is quicker, too. And the helpers that prepare new shaders (small programs of the graphics chip) now let the game go first
- **LEGO City with an added graphics driver:** there was a mistake in how RocsU used memory again, and it fits the crash after a minute. Repaired
- **SUPER MARIO 3D WORLD:** the log shows that the crash was inside the graphics driver that was added (T31 v2), while it prepared a shader. Please try the device's own driver. After a crash like this, RocsU now says so in the log, with the names of the shaders
- **Minecraft: Story Mode:** the blurry clothes are **not** repaired yet: we do not know the reason. The log now lists the sizes of the textures (the pictures on things) that the game uses, and which system functions took the longest. That should show it
- **Mario Tennis: Ultra Smash** still cannot start: 141 functions are missing. Some of them play videos, which is a large piece of work

**Tested:** on Linux, also with an emulated ARM64 processor: the new functions, four readers of one .wua at the same time, names of logs, and all older tests. The app itself in an Android emulator.
**Not tested:** a real device, and the real games. The Wind Waker HD can stop at the next missing thing. Please send the logs after trying.

## 0.0.15 (build 41)

**SUPER MARIO 3D WORLD: all 162 system functions that it needs are there now, so RocsU lets you run it for the first time.**

**You do not need to build your games again** if you built them with 0.0.14-i or newer.

- **SUPER MARIO 3D WORLD:** a system function is a small service of the Wii U that a game calls. Your log named 162 that were missing. New are, for example:
  - The mixer that decides how loud every sound is on the left, on the right and on the GamePad
  - Unpacking data, a second way to hand out memory, and letting a game read and change the points of a picture
  - Everything for the internet: accounts, friends, messages and downloads. RocsU has no internet for games, so it answers like a Wii U without a connection
- **Two of them stop the game on purpose:** nobody has written down yet what they do (`ACPMiiWrap` and `ACPMiiUnwrap`, for Mii characters). If the game uses them, the log says so
- **Letters:** a game that asks for the Wii U's own font gets RocsU's font, because the real one belongs to Nintendo. It has the letters of Western Europe, so other letters can be missing
- **Other games:** Mario Tennis: Ultra Smash and The Wind Waker HD should have shorter lists of missing functions now. Please press "Try to start" again and send the new log
- **The background:** all rocks are blue now. Some had yellow sides

**Tested:** on Linux, also with an emulated ARM64 processor: a new test program for these functions, run 10 times with its threads in different orders, the mixer compared with the right numbers, and all older tests.
**Not tested:** a real device, and the real game. It can stop at the next missing thing or show a wrong picture. Please send the log after trying.

## 0.0.14-k (build 40)

**LEGO City Undercover: the processor and the graphics chip now work at the same time, and the sound should no longer be cut off. Minecraft: Story Mode can draw.**

**You do not need to build your games again** if you built them with 0.0.14-i or newer.

- **LEGO City, busy scenes:** the log showed that the processor (9 thousandths of a second) and the graphics chip (14) worked one after the other, not at the same time. Together that is 23, and 60 pictures a second leave only 16.7. There were two reasons, and both are changed:
  - The game asks in every picture "is everything drawn?", and RocsU waited for the whole picture. Now it only waits for an answer when the game really looks at it
  - The chip got its work at the end of the picture. Now it gets the first part as soon as it has nothing to do
- **LEGO City, sound:** when the game moved a picture to another place in memory, RocsU stopped all three cores of the game until the chip had caught up, up to 38 thousandths of a second. The sound stopped with them. Now the core that asks does this by itself, as on a Wii U, and the others go on
- **Sound in general:** a game that is a little late no longer loses pieces of its sound: it catches up. After a hole, RocsU keeps a little more sound ready
- **Minecraft: Story Mode, black screen:** all 30,158 drawings were left out because of one setting that RocsU misread. Repaired
- **Minecraft: Story Mode, stop after a minute ("a special state of the graphics chip: 5"):** the game copies the depth of a picture into a picture of colors. RocsU can do that now
- **Mario Tennis: Ultra Smash** still cannot run. But "Try to start" now writes the names of all missing system functions into the log, and that list is needed for the next step
- The log now says how fast the cores are allowed to be, how long RocsU waited for the screen, and how often the chip got work early

**Tested:** on Linux, also with an emulated ARM64 processor, and with a graphics chip made of software: copying depth into colors, the settings of Minecraft, asking for answers right after "is everything drawn?", sending a picture in many parts, more sound after a hole, and all older tests.
**Not tested:** a real device, and the real games. So we do not know yet how close LEGO City comes to 60, and Minecraft can stop at the next missing thing. Please send the log after playing.

## 0.0.14-j (build 39)

**LEGO City Undercover should run smoother and gets its missing shadows, and Minecraft: Story Mode gets past its first error.**

**You do not need to build your games again** if you built them with 0.0.14-i.

- **Fewer sudden stops:** the slowest pictures in LEGO City (up to 358 thousandths of a second) waited for new shaders, the small programs of the graphics chip. RocsU now prepares most of them beside the game. A new object can appear a moment later instead
- **Shadows in LEGO City:** about 54,000 drawings were left out because RocsU could not read the game's shadows. It draws the shadows for near and far things one below the other, in one tall picture. RocsU can read that now
- **Less work for the processor:** games take and give back "locks" (so that two cores do not change the same thing at once), up to millions of times while loading. That is much shorter now. The same for the question "can this be seen?", which LEGO City asked about 20,000 times for one picture
- **Less work for the graphics chip:** a picture that begins with one color is no longer written to memory first, the chip waits less between two steps, and it gets its work before RocsU waits for the screen
- **Minecraft: Story Mode:** "a shader without a place in memory" is repaired
- The log now says how long the graphics chip itself worked for a picture, so the next slow part is easier to find

**Good to know:** the first time you play a part of a game, RocsU still has to prepare its shaders. It remembers them, so the second time is smoother.

**Tested:** on Linux, also with an emulated ARM64 processor, and with a graphics chip made of software: shadows in one tall picture, shaders in the new place, two cores that want the same lock at the same moment, and all older tests.
**Not tested:** a real device, and the real games. So we do not know yet if LEGO City stays at 60. Please send the log after playing.

## 0.0.14-i (build 38)

**LEGO City Undercover and Minecraft: Story Mode find all the system functions that were missing, and the "label is too far" error is repaired.**

**Please build all your games again, each of them once.** RocsU asks you to. Your saves stay.

- **"Build failed ... label is too far"** is repaired. Very large games, like Mario Tennis: Ultra Smash, have parts that were too far away from each other. RocsU now puts more connections in between
- **LEGO City Undercover:** 110 functions of the Wii U were missing. All of them are there now
- **Minecraft: Story Mode:** 69 functions were missing. They are there now, too, and an instruction that it uses about 2000 times ("lwsync") is known
- **What is new in detail:** making, removing and renaming files and folders, files that a game needs only for a short time, stopping a thread, older sound functions, graphics memory that is handed out by the Wii U's library, and messages from the graphics chip to the game
- **"Can this be seen?"** A game can now ask the graphics chip how much of an object is visible. Games use this to leave out what is behind a wall, which is less work
- Some games write the names of the Wii U's libraries in another way (with ".rpl" at the end). RocsU said that all their functions were missing. That may be the reason for the very long list of Super Mario 3D World
- **Less than on a Wii U:** the game hears that there is no internet and no Miiverse (Nintendo closed it in 2017). A certain echo effect is silent, so rooms can sound dry. The brightness setting of the TV picture ("gamma") does nothing yet

**Tested:** on Linux, also with an emulated ARM64 processor: three new test programs for the new functions, a very large made-up program for the "too far" error, and all older tests. Counting visible points was tested with a graphics chip made of software.
**Not tested:** a real device, and every real game: LEGO City Undercover, Minecraft: Story Mode, Mario Tennis: Ultra Smash and Super Mario 3D World. They will get further than before, but they can stop at the next missing thing. Please send the log then.

## 0.0.14-h (build 37)

**Your games in ES-DE, Daijisho, Cocoon and iisu, a sound when the rock gets its color, and a page for the Wii U's own controls.**

**You do not need to build your games again** if you built them with 0.0.14-e or newer.

- **Add to Frontend (settings):** shows your built games in another app that has all your games. Choose Cocoon, iisu, Daijisho or ES-DE, and follow the short guide. RocsU makes the needed files itself: you never have to edit one
- For this, RocsU keeps a small file for every built game in the folder RocsU-Games. It holds no game data. New builds are added by themselves
- A game that a frontend starts opens at once, and when you stop it you are back in the frontend
- Before RocsU changes a file of ES-DE or iisu, it keeps a copy in Documents/RocsU Frontends/Before RocsU
- **New sounds:** while a game is built or an update is downloaded, a gem rings a little higher for every part of the rock that gets its color. When the rock is finished, it shines with a sound of its own
- **Wii U controls:** the menu of a running game (Back button) has a new page for what only a Wii U has: touch screen, turning the GamePad, microphone and vibration. Turn each on or off, or all of them with one press
- **"Relocation type 68 is not supported yet"** is solved. Some games, like Minecraft: Story Mode, give every thread its own copy of some variables. RocsU can do that now. The next thing that such a game needs may still be missing: "Check game" shows it
- **Repaired:** with "All at once", a game could stop with "stopped (reason 2) at 0100...". This happened when a part of the game ended with a certain kind of call to the system. It was wrong since 0.0.14-f, and the new test program found it

**Tested:** in an Android emulator, with a small test game and made-up files of ES-DE and iisu: making the frontend files, starting a built game from outside in two ways (by file path and by address), coming back after stopping it, and the switches on the new page. Variables for each thread, on Linux and with an emulated ARM64 processor, with a new test program.
**Not tested:** a real device, how the new sounds are to listen to, a real game with the Wii U controls switched off, and the four frontends themselves. Their guides come from their documents and from other apps that are added in the same way, so a step may look a little different. Minecraft: Story Mode was not tested either.

## 0.0.14-g (build 36)

**A crash now says where it happened, a log can be sent as a file, and there is a new, simpler app icon.**

**You do not need to build your games again** if you built them with 0.0.14-e or newer.

- **Crashes:** a user's added graphics driver (a Turnip build) crashed while Captain Toad started, and the log could not say why. Now RocsU writes down which part crashed and where. This is not a repair yet: it is how we find the reason
- **After a crash the log is saved by itself**, in Documents/RocsU Logs
- **"Share" on the log pages sends the log as a file.** As a message it was too long, and its end was cut off
- **New app icon:** a cut stone in the shape of a U, in two flat colors. It also works with Android's themed icons
- The prepared graphics of your device's own driver and of an added driver are now kept apart, so changing the driver no longer throws away the work of the other one

**Tested:** in an Android emulator: programs that we made crash on purpose, sharing, and the icon. On Linux: our own programs with a real Turnip driver (Mesa 26.3.2) that acts as if it had an Adreno 740. It accepts all our programs and test shaders without a crash. Without a real chip nobody can see whether its pictures are right.
**Not tested:** a real device. The crash of the added driver is not explained yet.

## 0.0.14-f (build 35)

**All three Wii U cores at the same time, and your own graphics driver.** Two big changes, each with its own switch in the settings, so you can compare.

**You do not need to build your game again** if you built it with 0.0.14-e. If you come from an older version, build it once. Your saves stay.

- **Processor cores (settings, on from the start):** a Wii U has three processor cores. Until now RocsU let them take turns on one core of your device. Now each gets a core of its own, as in Cemu. A game only gets faster by this if it really shares its work between the cores
- If a game stops, stands still or behaves strangely, set "Processor cores" to "One at a time". That is the old, slower and well tested way
- **Graphics driver (settings):** the driver is the part of the system that talks to the graphics chip. You can now add another one, like Turnip, as a .zip file. Only for Adreno chips (Snapdragon). RocsU brings none and downloads none: use only a file from someone you trust. It can be faster or slower, or not work at all
- If a driver does not show pictures, RocsU goes back to the device's own by itself, and tells you
- The log says which driver was used, and what each of the three cores did
- The code that opens a driver is libadrenotools by Billy Laws. Thank you!

**Tested:** on Linux, also with an emulated ARM64 processor: a new test program lets three cores fight over the same numbers, locks, messages and timers, and nothing gets lost. Three times the work takes the same time as before (with turns: three times as long). Our own programs also run in this way. In an Android emulator: adding, refusing and leaving a driver, and the graphics test with all cores at once.
**Not tested:** a real device and a real game. No real driver was ever loaded: that needs a Snapdragon chip. We do not know yet how much faster a game gets.

## 0.0.14-e (build 34)

**The game's own code runs with much less work.** This is the first big speed step for games that are too slow.

**You must build your game again once.** The app asks for it. Your saves stay.

- **What was slow:** RocsU turned the Wii U's instructions into your device's instructions, but each of them read its numbers from memory and wrote the result back. That was right, but far from "native" speed. Now numbers stay inside the processor as long as possible, as in other fast translators
- Calculations with floats, which games use for everything that moves, gain the most. Turning whole numbers into floats no longer needs the slow way
- The log now also says how often the slow way is still needed

**Tested:** on Linux with an emulated ARM64 processor: about 200,000 single instructions and 13,000 random programs give exactly the results of our slow, simple interpreter. A test with a lot of matrix maths takes 163 ms and not 542, whole numbers 61 and not 85, a list with small steps 126 and not 130. Your device will give other numbers.
**Not tested:** a real device and a real game. We do not know yet how many more pictures a second this gives. The transparent coins are not fixed.

## 0.0.14-d (build 33)

**Repairs a mistake of 0.0.14-c: games got stuck at about 30 pictures a second.**

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **What went wrong:** 0.0.14-c shows a late picture at once. But after that, a game that waits for the screen waited a whole extra refresh for every picture, and never got back to 60. That was our mistake: the test only tried one way of waiting, and games use three
- **Now RocsU catches up,** as the Cemu project does it: after a slow picture, the next ones may come sooner, until the lost time is made up. Late pictures are still shown at once
- **Two things of 0.0.14-c are taken back:** exact rounding in shaders, which was the try for the transparent coins, and a rule for endless numbers in shaders, which "What's new" did not mention and should have. Both cost the graphics chip time, and nobody has seen that they help. So the coins are not fixed yet
- While you play, preparing new things now uses two threads and not four
- From this version on, most updates keep the prepared graphics on your device. This one still starts a new list

**Tested:** on Linux, with a program that waits in all three ways. With 20 ms for each picture it gets 49 a second. With quick pictures and a slow one now and then it gets 58, where 0.0.14-c fell to 32.
**Not tested:** a real device. We found this mistake in our code, and it fits the 29 pictures a second that were seen on an AYN Thor Max, but only the device can show that nothing else is wrong.

## 0.0.14-c (build 32)

**Heavy scenes: no more sudden fall from 60 to 30 pictures a second.**

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **A late picture is shown at once.** Until now, a picture that was only a little late waited for the next refresh of the screen, as on a real Wii U. So 60 pictures a second fell straight to 30. Now a scene that needs 20 ms for each picture runs at about 50. A scene that needs even longer still runs slower than 50
- **Drawing costs less work.** RocsU now keeps the lists of what each shader reads, instead of making new ones for every drawing
- **"Getting the graphics ready", with a progress bar.** From the second start on, RocsU prepares everything that it has drawn before, and only then starts the game. Until now this happened while you played. **The first run with this version makes a new list**, so the bar comes from the second start on
- **Coins that become transparent: a try.** Things that a game draws twice must land on exactly the same points both times. RocsU now makes sure of that. We do not know yet whether this was the reason
- **"Share log" is much shorter,** so it should not be cut off any more. It now holds everything about the slowest part of your run

**Tested:** on Linux. A program that needs 20 ms for each picture went from 29 to 49 pictures a second. The work to hand over the drawings of our heavy test scene fell from about 0.95 to 0.3 ms on a PC. The progress bar and the short log work in an Android emulator on a PC.
**Tested on an AYN Thor Max with 0.0.14-b:** touch (level 3) and turning the device work.
**Not tested:** this version on a real device. We do not know yet how fast the final scenes of Captain Toad are, whether the coins are right, or whether vibration can be felt.

## 0.0.14-b (build 31)

**Turning the device, and vibration.** These were the two things that 0.0.14 still called "Not made yet".

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **Turning the device:** the game now feels how you turn and tilt your device, as a Wii U feels its GamePad. In games that use it, this moves the camera
- **Vibration:** when a game makes the GamePad shake, your device or your controller shakes
- Each has its own switch on the controls page in the menu: press Back in a game, then open the page with the gamepad sign. If the camera moves when you do not want it to, switch "Turning the device" off there
- The sensors are only used while the game runs, not while it is paused

**Tested:** on Linux, against directions that were read from a real Wii U GamePad (noted by the Cemu project). In an Android emulator on a PC: faked sensors reach the game with the right directions, and Android gets every vibration with the right length and strength.
**Not tested:** a real device, and Captain Toad. We do not know yet how strong the vibration feels, or how much battery the sensors need.

## 0.0.14 (build 30)

**The things that only a Wii U has: touch, and blowing into the microphone.** And you can now choose every button yourself.

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **Touch:** the game's picture is now also the touch screen of the Wii U's GamePad. Tap or drag on it with a finger, on whichever screen the game is
- **Blowing into the microphone:** some games want that. Hold a button instead: L3, which means pressing the left stick. You can choose another one. The game gets a wind noise that RocsU makes. Your device's own microphone is never used
- **A new page for the controls:** press Back in a game and open the page with the gamepad sign. Select a Wii U button, then press the button that you want for it. You can also reverse the camera, switch touch off, and put everything back as it was
- **Changed:** L3 now blows, so nothing presses the Wii U's left stick any more until you choose a button for it

**Not made yet:** moving the camera by turning the device, and vibration. The page says so too. The second screen does not show the GamePad's own picture yet.

**Tested:** on Linux, with a test program that is touched, dragged on and blown into. In an Android emulator on a PC: real taps and swipes land in the right place, and choosing a button works.
**Not tested:** Captain Toad. We do not know yet whether its touch levels, such as level 3, can be finished.

## 0.0.13-d (build 29)

**About the short pause when a level starts,** and other moments with many new things at once.

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **RocsU remembers what a game needs to draw.** The log of 0.0.13-c showed it: the slowest picture at the start of a level took 272 ms, and 220 of them were waiting for shaders (small programs that draw something). Now RocsU keeps a list of them on your device, and gets them all ready in the background when the game starts. **This helps from the second time on:** the first run with this version makes the list, and so does the first visit to every new level
- The list is made from your own game and never leaves your device. "Delete the build" deletes it too. If something in it is damaged, or the game crashed while it was used, RocsU makes a new one
- **New in the log:** how many shaders were remembered, and whether a game uses dots for transparency. RocsU does not draw those dots yet, and until now it did not say so

**Not repaired yet:** coins that become transparent from some viewpoints in Captain Toad. We do not know the reason yet. A photo of it helps. New textures at the start of a level, and files that the game reads, can still make single pictures late.

**Tested:** on Linux. A second run has everything ready before it is needed, damaged lists are not used, and the picture is the same.
**Not tested:** Captain Toad with this version, and how much shorter the pause gets on a handheld.

## 0.0.13-c (build 28)

**Only about the frame drops when something happens,** such as getting the diamond or pulling a plant. It also has the sound repair of 0.0.13-b.

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **New effects no longer stop the picture:** when something appears for the first time, the graphics chip's driver has to prepare a shader for it (a small program that draws something). Until now the whole picture waited for that. Now two helpers do it on the side. A new thing can be missing for a few pictures, and then it is there. Menus and effects over the whole screen still wait, so that nothing flickers
- **More reserve:** Android makes the processor just fast enough for the time we ask for. We asked for 14 ms for each picture, of 16.7 ms that a smooth game has. Your log shows that the game used almost exactly that, so there was no room for anything extra. Now we ask for 11 ms. **This may use more battery.** Tell us if the device gets hotter
- **Graphics memory is used again** and not asked for anew every time, which can take several milliseconds
- **The kept shaders are saved in a quiet moment,** and not right after something new appeared
- **New in the log:** the five slowest pictures of every part of the run, and what each of them waited for

Please play the first level, get the diamond and pull a few plants. Then press Back and choose "Share log". Please also say: does it still drop at these moments? Is anything missing or flickering for a moment?

**Tested:** on Linux, with a cube that appears in the middle of a run and whose shader takes 900 ms on purpose. Before, one picture stood still for more than 900 ms. Now no picture waits for it, and the cube is drawn correctly after that.
**Not tested:** Captain Toad with this version, and how much smoother and how much hotter a handheld gets. Heavier scenes than the first level are not tested either. If drops remain, the new lines in the log say why.

## 0.0.13-b (build 27)

**Only about sound.** On a Thor Max, 0.0.13 did not repair the sound: you heard something for 1 or 2 seconds, then nothing for 15 to 20 seconds, then a short blurt. So our explanation in 0.0.13 was wrong, or only a small part of it. Sorry. Your log shows that the sound now arrives on time, so the silence was made inside RocsU's own sound code.

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **Music that is loaded bit by bit:** a long piece of music does not fit into a small memory. So a game loads it in blocks: while one block plays, it says "go on with that one next". From that moment, RocsU counted wrongly and read an empty part of the memory. Empty memory is silence. This is a mistake in RocsU, and it is corrected
- **Jumping back:** when a piece of sound was due while the game was in the middle of a change, the music jumped back a little and could miss the end of a block. That is corrected, too
- **Too many loud sounds at once:** your log shows that all sounds together reached up to 204% of the loudest that is possible. RocsU cut off everything above 100%, which crackles. Now it turns all of it down for a moment. RocsU also ignored how loud the game sets the TV and the GamePad as a whole, and now it listens
- **New in the log:** how long it was silent although something played, the longest silence, and how many voices were in exactly this situation. If the sound is still not right, this shows where to look
- **Still missing:** sound that a game plays only on the GamePad, and some sound effects such as the chorus

Please play the first level again, press Back and choose "Share log". Please also say: does the music go on without stopping? Do jumps, gems and plants have their sound?

**Coming next, in 0.0.13-c:** the frame rate that drops when you get the diamond or pull a plant.

**Tested:** on Linux, with a new test program that plays music in blocks, as games do. The old version loses about 3 of 10 parts of it. This version loses nothing, not one of 67,000 samples.
**Not tested:** Captain Toad with this version. The mistake is real and fits what you hear, but only your ears and the log can say if it was the only one.

## 0.0.13 (build 26)

**The sound that went on and off, the jitter and the slow first level.** On a Thor Max, 0.0.12 could be heard for the first time. But in the first level of Captain Toad: Treasure Tracker the sound kept going on and off, and the game made only about 29 pictures in a second. It needs 60.

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **Sound that goes on and off:** a game changes its sounds many times in a second, in a part of its own. When the game was busy, that part got its turn too late, and volumes slid past their goal: too loud, then silent. Now it gets its turn first, and a volume cannot slide too far any more. This fits your log well, but only your ears can confirm it
- **Speed:** the drawing work is now shared by **two** cores of the processor. Before, one core did all of it and needed about 27 ms for a picture. A smooth game allows 16.7 ms
- **Speed:** RocsU asks Android for the faster cores, and tells it after every picture how long the work took. Your device may use a bit more power while a game runs
- **New: sound effects in the app.** Up, down, left, right, select, back, settings, on, off, start building, finished, something went wrong, an update and more: 21 sounds, each different, all made of stone, gems and drops of water
- **New: lobby music.** RocsU's own tune, played on stones and gems in a cave. It stops when a game starts, and stays silent while you listen to something else. Both can be made quieter or switched off under "More"
- **New in the log:** which part of the game is busy, which system functions it calls most, how often sound came late, and how fast the processor's cores run
- **Still missing:** sound that a game plays only on the GamePad, one kind of shader that Captain Toad uses, and settings for frame rate and picture quality

Please play the first level again, press Back and choose "Share log". Please also say: does the sound still go on and off? Is it smoother? Do you like the music?

**Tested:** on Linux, with our own test programs. A new one keeps all three cores busy: without this change, its sound thread is late 299 times out of 300. The app was also tried in an Android emulator: the settings, the music starting and stopping, and one of our programs with its menu.
**Not tested:** Captain Toad with this version, and how fast it is on a handheld. The app's music and sounds were measured, but not heard by a person yet.

## 0.0.12 (build 25)

**No sound, and jitter.** On a Thor Max, 0.0.11 made about 45 pictures in a second (0.0.10 made 29) with the right colors. But Captain Toad: Treasure Tracker was completely silent, although 0.0.11 promised sound. Sorry about that.

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **Sound: a mistake of ours is corrected.** RocsU gave a wrong answer when a game asked "may I change my sounds now?". A careful game then never starts a sound. This fits what happened, but we can only be sure when you hear it
- **Less jitter:** the graphics chip's driver needs time for every new shader (a small program that draws something). RocsU now keeps the result for the next run. **The first run still stutters.** From the second run on, the same places should be smoother
- **Speed:** 3D shapes that stay the same are now kept in the graphics chip's memory, and not prepared again for every picture. In our test scene, this part takes about 1 ms and not 3 ms
- **New in the log:** how many sounds the game starts, and how loud they are at each step. If it is still silent, this shows where the sound gets lost
- **Still missing:** sound that a game plays only on the GamePad, one kind of shader that Captain Toad uses, and settings for frame rate and picture quality

Please play the same place **twice** (close the game in between), press Back and choose "Share log" after the second time. Please also say: do you hear anything? Is the second time smoother?

**Tested:** on Linux, with our own test programs. One of them now starts its sounds as carefully as a game may do.
**Not tested:** Captain Toad with this version, this version on a handheld, and how much the kept shaders help (our PC's graphics driver keeps nothing there).

## 0.0.11 (build 24)

**Sound**, and a big step for the speed. With 0.0.10 on a Thor Max, Captain Toad: Treasure Tracker made about 29 pictures in a second (it needs 60) and was silent.

**You do not need to build your games again** if you built them with 0.0.9-d or newer.

- **New: sound.** Music and effects are unpacked, mixed and played, with the game's own echo and other effects. You hear what the TV would play. It stops when the game rests, and goes on when you plug in headphones
- **Speed:** the game and the drawing now work **at the same time**, on two cores of the processor. Before, the game stood still while RocsU drew
- **Speed:** less work for each drawing: settings that stay the same are not sent to the graphics chip again, and shapes are read faster
- **New in the log:** how long the game and the graphics take, side by side; how loud the sound is; and how often sound came too late
- **New test in "Test RocsU":** what sounds sound like
- **Still missing:** sound that a game plays only on the GamePad (the log says if there is any), one kind of shader that Captain Toad uses, and settings for frame rate and picture quality

Please play for a minute, press Back and choose "Share log". Please also say: do you hear music and effects? Do they crackle? Is it faster? Do the colors look right?

**Tested:** on Linux, with our own test programs. The mixed sound is compared with our own calculation, sample by sample.
**Not tested:** sound from a real speaker, Captain Toad with this version, and this version on a handheld. We do not know yet if it reaches full speed.

## 0.0.10 (build 23)

Captain Toad: Treasure Tracker can be **seen and played** on a Thor Max since 0.0.9-f: Lollipopps-Dev finished the first challenge. Two things were wrong: the colors, and the speed. This version works on both.

**You do not need to build your games again** if you built them with 0.0.9-d, e or f.

- **Colors:** a game can ask the console to change its finished picture to the kind of colors that a TV expects (sRGB). RocsU did not do that. Such a picture looks too dark, with too much contrast. Now it is done
- **Speed:** RocsU read the whole memory of every picture again and again, many times for each picture on the screen, only to see if it had changed. Now it listens when the game says what it changed, and otherwise looks at small parts. In our test with one large picture, this reads less than a tenth of the memory
- **Speed:** less waiting for the graphics chip when a game sends its work in many small parts
- **New in the log:** where the time goes, for example game code, textures or waiting. With this we can find the next slow part
- **Still missing:** sound

Please play for a minute, press Back and choose "Share log". Please also say if the colors look right now, and if it is faster.

**Tested:** on Linux, with our own test programs. The colors are compared with calculated pictures.
**Not tested:** Captain Toad with this version, and this version on a handheld. We do not know yet how much faster it is, or if it reaches full speed.

## 0.0.9-f (build 22)

With 0.0.9-e on a Thor Max, 83 of every 100 drawings of Captain Toad: Treasure Tracker were made (before: 14 of 100). The rest had one cause, and this version repairs it. There is also a menu inside the game now.

**You do not need to build your games again** if you built them with 0.0.9-d or 0.0.9-e.

- **Fixed:** games use the same memory for one picture after another. RocsU also looked at the old picture there, and then gave up. Now the newest picture counts. The glow, light and shadow steps of Captain Toad were left out because of this
- **New: a menu inside the game.** Press the **Back** button (not B). On a handheld with two screens it opens on the lower one. Use it with your fingers or with the buttons; L and R change the page
  - Back to the game, pause, arrange screens (the game above or below), back up the save, controllers, share the log, and stop the game
  - **Your game:** where you left off, how long you played, speed and battery right now, and your save
  - **Display:** show the speed over the game, how the picture fills the screen, and filters (old TV, warm, dark)
  - **Controls:** swap A with B and X with Y, if they feel the wrong way round
  - **Menu settings:** whether the game pauses, and what the lower screen shows while you play
- **New:** the game rests when you leave the app for a moment, and goes on when you come back. Before, it ended
- **Changed:** holding + and - for one second opens the menu, too. To leave a game, choose "Stop the game"
- **Later:** settings for frame rate, picture quality and frame generation. The menu says so. Putting a backup back is not in the app yet

Press "Run", wait a minute, then press Back and choose "Share log". Please also say what you saw.

**Tested:** the graphics and the pause on Linux, and the menu in the Android emulator, with our own test programs.
**Not tested:** Captain Toad with this version, and this version on a handheld. The picture may still be wrong or black.

## 0.0.9-e (build 21)

With 0.0.9-d on a Thor Max, Captain Toad: Treasure Tracker did not freeze any more: it ran for a minute and made about 44 pictures per second. But most of its drawings were left out. This version repairs every reason that was in that log.

**You do not need to build your games again** if you built them with 0.0.9-d.

- **New: the controls.** All buttons and both sticks reach the game, as the Wii U GamePad
- **Changed:** B now belongs to the game. To leave a game, **hold + and - (Start and Select) for one second**, or go back in Android
- **New:** painting on several pictures at a time, stencils (masks that say where to paint), depth that is moved a little (for shadows and things on walls), and drawing only depth
- **New:** painting on one size or layer of a larger picture, and reading a picture while painting on it. Games do this for glow and reflections
- **New:** shaders that look up a table at a place they calculate, for example for characters that move their arms and legs
- **New:** drawing single points
- **Simpler than on a console, and the log says so:** where the graphics chip cannot mix the points of a picture, RocsU takes the nearest one, so some shadows can have hard edges. Smoothed edges (AA) are drawn without the smoothing

Press "Run", wait a minute, try the buttons, then hold + and - to leave. Please share the log, and say what you saw.

**Tested:** on Linux, with our own test programs.
**Not tested:** Captain Toad with this version, the controls on a real handheld, and this version on a handheld. The picture may still be wrong or black.

## 0.0.9-d (build 20)

Captain Toad: Treasure Tracker made its first 5 or 6 pictures with 0.0.9-c on a Thor. We could not see them, because the game paints in a kind of color that RocsU did not know. After about 5 seconds, everything froze.

**You must build your games again** after this update: open the game and press "Build". The translated code has changed.

- **Fixed:** a freeze. A game does several things at the same time, and one of them may wait in a tight loop for another one. RocsU never gave the other one its turn. Now every loop does
- **New:** 20 more kinds of colors to paint on, for example 10 bits for each color (the kind this game asked for) and numbers with a decimal point. Before, there were only 2
- **Better:** if a game still stands still, the log says where each part of it waits, and for which address
- **Fixed:** clearing a picture with sRGB colors gave colors that were too dark
- **Fixed:** the second reason why the sound test in "Test this device" could fail by chance

**Do not expect to play yet.** Press "Run", wait a minute, press B if it is still running, and share the log.

**Tested:** on Linux, with our own test programs.
**Not tested:** Captain Toad with this version, and this version on a handheld. The new way of taking turns costs a little speed; how much on a handheld is not measured.

## 0.0.9-c (build 19)

The next step with Captain Toad: Treasure Tracker. On a Thor, 0.0.9-b came more than 20 times further into the start of the game (109,539 calls to the system instead of 4,936), then asked for the Wii U's window for error messages.

- **New:** the library for that window, all 23 functions. It stays hidden, as long as nothing is wrong. If the game really wants to show an error, RocsU stops and writes its number into the log
- **Better:** the log now lists every function that a game looks up while it runs and that RocsU does not have, so several can be repaired at once
- **Partly fixed:** the sound test in "Test this device" could fail by chance on a busy device. One of two reasons is repaired; the other one follows in the next version. If it fails, run it again

**Do not expect to play yet.** Press "Run", wait a minute, press B if it is still running, and share the log.

**Tested:** on Linux, with our own test programs.
**Not tested:** Captain Toad with this version, and this version on a handheld.

## 0.0.9-b (build 18)

A repair, thanks to the first try with Captain Toad: Treasure Tracker on a Thor. It came through the setup of the graphics, then stopped with "a thread function got an address that is not a thread".

- **Fixed:** a game may prepare a thread (a part of the program that runs at the same time as the others) before it creates it. RocsU refused that
- **Better:** if a thread function still gets something wrong, the log now also says the address

**Do not expect to play yet.** The next stop is likely. Press "Run", wait a minute, press B if it is still running, and share the log.

**Tested:** on Linux, with our own test program doing the same as the game.
**Not tested:** Captain Toad with this version, and this version on a handheld.

## 0.0.9-a (build 17)

The first real try to play. All system functions that Captain Toad: Treasure Tracker asks for now exist, so its gold button now says "Run".
**Do not expect to play yet.** You will most likely see a black screen or wrong pictures, and there is no sound. This version is for finding out what is still missing.

- **New:** the Wii U's sound library, 61 functions. You cannot hear anything yet, but the timing is right: the game waits for its sounds, so they must start, repeat and end at the right moment
- **New:** the last 38 graphics functions of this game, for example whole sets of settings that a game switches between, and copies of pictures
- **New:** shapes with four corners, fans, loops and lines
- **New:** if a real game draws something RocsU does not know yet, that part is left out, and the game goes on. The log lists every left out thing by name, and how often
- **New:** the log says every now and then how many pictures were drawn, and what the game waits for if it stands still
- **New:** three more tests in "Test this device"

**What helps most:** build Captain Toad again if RocsU asks for it, press "Run", let it run for about a minute, press B, and share the log.

**Tested:** on Linux, with our own test programs. The new test picture matches the calculated one, and the sound test gave the same right result 10 times out of 10. 7 mistakes planted on purpose were all found.
In an Android emulator, the app showed the right test picture, and leaving with B put the list of what is missing into the log.
**Not tested:** Captain Toad itself, "Test this device" with the new tests, and this version on a handheld.

## 0.0.8-c (build 16)

RocsU Native can now show textures: the pictures that are glued onto shapes, like the bark on a tree or the face of a character.
**Games cannot be played yet.** Next is 0.0.9: the first picture of a real game.

- **New:** the Wii U shuffles its pictures in memory to read them faster. RocsU puts every point back in its place
- **New:** 29 kinds of textures, also the packed ones that games use most (BC1 to BC5), with their smaller sizes for things far away
- **New:** flat pictures, lists of pictures, 3D pictures, and cubes of six pictures, which games use for the sky and for reflections
- **New:** all the usual ways a shader reads a picture: single points, mixed points, comparing with depth (for shadows), and more
- **New:** a program can draw a picture and then use it as a texture, like a screen inside the game
- **New:** 21 more graphics functions
- **New:** "Test the graphics" now draws cubes with textures, and a small screen that shows its own drawing
- **New:** four more tests in "Test this device". One reads textures in more than 86,000 ways and checks every answer

A texture that RocsU cannot read yet stops the program, and the log says what it was. It never shows something wrong on purpose.

**Tested:** on Linux and in an Android emulator, each with another graphics chip made in software: every answer is right, and "Test the graphics" passed in the app, in the emulator. The test picture matches the calculated one at every point (at most 1 of 255 color steps apart).
The places of 137 million points were compared with two other projects, Cemu and decaf-emu: no difference. 12 mistakes planted on purpose were all found.
**Not tested:** this version on a handheld. Please run "Test the graphics" and "Test this device", and tell me the results.

## 0.0.8-b (build 15)

A repair for the shader translator, found by the first run on a real graphics chip.
**Games cannot be played yet.** Textures, the pictures that are glued onto shapes, move to 0.0.8-c.

- **Fixed:** "1 divided by the square root of minus zero" lost its minus sign on the Thor's graphics chip (Adreno 740). RocsU now works out this case itself
- **New:** "Test this device" lists which answers with endless numbers or "not a number" differ from the console, and says if the graphics driver can keep such numbers

**Tested:** on Linux, also with a pretended driver that makes the same mistake: all 32,512 shader answers are right. With 0.0.8-a, on a Thor Max: "Test the graphics" passed, and 19 of 20 tests in "Test this device".
**Not tested:** this version on a handheld. Please run "Test this device" again.

## 0.0.8-a (build 14)

RocsU Native can now translate shaders: the small programs a game brings along to tell the graphics chip how things look.
**Games cannot be played yet.** Next is 0.0.8-b: textures, the pictures that are glued onto shapes.

- **New:** a shader translator, from the Wii U's graphics chip to Vulkan. It runs on your device, in one step
- **New:** 97 kinds of calculations and conditions, loops, "if", and leaving out points
- **New:** the numbers that a game hands to its shaders (called uniforms), in both ways the Wii U has
- **New:** drawing many copies of a shape at once, and more kinds of shape data
- **New:** "Test the graphics" now draws three turning, lit cubes. All their shaders are translated
- **New:** four more tests in "Test this device". One lets your graphics chip do 32,512 calculations and checks every answer
- **Changed:** the hand-made shaders of the last versions are gone. "Check game" counts four more graphics functions as ready

A shader that reads a texture, or does something rare, stops the program and the log says what it was. It never draws something wrong on purpose.

**Tested:** on Linux and in an Android emulator, each with another graphics chip made in software. All 32,512 shader answers are right, not counting 17 with endless numbers or "not a number" that the emulator's chip does differently.
The pictures of the cubes and the triangle match the ones we calculated at every point (at most 1 of 255 color steps apart). 15 of the test shaders and those of the cubes were made by LLVM, a compiler that knows nothing about RocsU.
30,000 damaged shaders did not crash it. Of 12 mistakes planted on purpose, 11 were found; the software chip hides the last one. "Test the graphics" passed in the app, in the emulator.
**Not tested:** this version on a handheld. Please run "Test the graphics" and "Test this device", and tell me the results.

## 0.0.7-c (build 13)

A new look for settings, game pages and updates, as asked for after the first tests.
**Games cannot be played yet.** Next is 0.0.8: textures, and translating a game's own shaders.

- **New:** when a newer version is out, a card over almost the whole screen tells you, with everything that is new. "Update now" downloads it right there; B or "Not now" closes it
- **New:** every game gets its own rock color when it is built. There are 16, from ruby to onyx, and none is used twice until all are taken. Small gems under the covers have the same color
- **New:** "Rock color" on the game page gives a game the next free color
- **New:** the game page and the settings are now cards with a picture, a name and how it is right now
- **New:** the second screen explains the selected card. Without a second screen, the explanation is at the bottom
- **New:** "Files" shows where a game and its build are, how large they are, and can delete the build
- **New:** "About" with the credits. The two tests remember their last result
- **Changed:** a rebuilt or updated game keeps its color

Graphics settings, controls and mods will get cards too, once they really do something.

**Tested:** in an Android emulator on a PC: the update card by itself, with a damaged download and with a real install; 9 built games with 9 different colors, also after the update;
all cards by gamepad and by touch; wide and tall screens; a second screen. The color choice was also tried with 20,000 made-up shelves. From 0.0.7-b, on a Thor Max: "Test the graphics" passed, and the update from inside the app worked.
**Not tested:** this version on a handheld. You will see the update card for the first time when the version after this one comes out.

## 0.0.7-b (build 12)

The first picture: RocsU Native can draw.
**Games cannot be played yet.** The two test shaders in this version are made by hand. A real game brings its own, and translating those comes with 0.0.8.

- **New:** the first part of the Wii U's graphics library (GX2) runs on Vulkan, the graphics system of your handheld: clearing the screen, triangles, depth, mixing colors, and lists of drawing commands
- **New:** "Test the graphics" under "More". You see a turning triangle for 3 seconds, then a still picture that the app compares point by point with the one we calculated
- **New:** programs that draw get their own full screen. B goes back
- **New:** a third test program, "RocsU Triangle", and two more tests in "Test this device"
- **Changed:** "Check game" now counts these graphics functions as ready

Vulkan 1.3 is needed. If your device does not have it, the test says so.

**Tested:** on Linux with two software graphics drivers: the still picture is right on every point (largest difference 1 of 255), with no complaint from
Vulkan's own checker, and planted mistakes are noticed. Translated ARM64 code asks for exactly the same drawing. In an Android emulator on a PC: the button,
the screen, the comparison, and leaving halfway. The emulator misses one Vulkan function, so there one step of the drawing was done in an older way.
**Not tested:** this version on a handheld, so please run "Test the graphics" there. The picture for the second screen is made, but not shown yet.

## 0.0.7-a (build 11)

RocsU Native now finds its own updates, and the rock moves with the D-pad.
**Games cannot be played yet.** The first graphics come with the next version.

- **New:** when the app opens, it asks GitHub whether a newer version is out. If so, the home page shows it in gold. Press Start (or the arrow at the top) to read what is new and to update from inside the app
- **New:** the app checks that the download is whole and is exactly the released file. Then Android asks you before it installs anything. Your games and saves stay
- **New:** "Look for an update" under "More". You can also turn off the automatic checks there
- **Fixed:** the rock did not move with the D-pad on handhelds whose D-pad works like a stick. The left stick should move it now too
- **Fixed:** the first press of A on a page could get lost right after opening the app

The app now needs internet access, only for this. It sends nothing about you, your device or your games.

**Tested:** Captain Toad reached its first graphics call 10 times out of 10 on an AYN Thor, with version 0.0.6. This version: a whole update
from inside the app with a gamepad, a damaged download (refused) and a D-pad that works like a stick, in an Android emulator on a PC.
The download code was also tested with the real GitHub.
**Not tested:** this version on a handheld, and the rock with the left stick. The next release will be the first real update from inside the app.

## 0.0.6 (build 10)

"Try to start": the first version that really starts your game.
**Games cannot be played yet.** There is no picture, no sound and no buttons. This version finds out how far a game gets.

- **New:** a "Try to start" button for a game that is built. It starts the game 10 times and stops at its first call for graphics. If the game stops earlier, the log says where and why
- **New:** 44 more system functions: switching between apps, the user account, saves, the GamePad, Wii Remotes and the microphone. For now the game sees a GamePad that nobody touches, no Wii Remotes and no microphone
- **New:** when a program stops with an error, the log shows its last calls to the system: only names, addresses and counts, no game data
- **New:** "Test this device" has one more test. All 14 must pass

**Tested:** the 0.0.5 version of this app passed all 13 tests on an AYN Thor. The new parts are tested on Linux, as PC and as ARM64 code
(in the QEMU emulator): our own test program starts like a game and reached the graphics 10 times out of 10.
**Not tested:** this version on a handheld, and whether a real game gets as far as the graphics. That is what the new button is for.
Six of the new functions are only stand-ins that do less than on a console. The log names each one a program uses.

What these functions must do was learned from Cemu and from the headers of wut. The code is our own.

## 0.0.5 (build 9)

The basics of the Wii U's system: memory, threads, locks, timers and files.
**Games cannot run yet.** Graphics, sound and buttons are still missing. Our own small test programs can run.

- **New:** 148 system functions and variables. Before, there was one. All 123 "coreinit" basics that Captain Toad asked for in "Check game" are among them
- **New:** a program can read its own game files, from a dump folder or straight from a `.wua` file, and has its own save folder. It cannot change the game's files or reach anything else on your device
- **New:** "Test this device" also runs our new system test 100 times, each time with the threads in another order. It takes a little longer now
- **New:** if a program's threads all wait for each other, it stops and says so. If a program is silent for 10 seconds, the log says that too
- **Changed:** a real game's own messages are not shown, only how many there were, so a log never holds game text
- **Changed:** games must be built again, because the build format changed

**Tested:** on Linux, as PC and as ARM64 code (in the QEMU emulator): 100 runs out of 100 with the interpreter and 100 out of 100 translated.
**Not tested:** this version on a handheld, and these functions with a real game.
Five of the functions are only stand-ins that do less than on a console. The log names each one a program uses.

What these functions must do was learned from Cemu and from the headers of wut. The code is our own.

## 0.0.3-b (build 8)

A new home page, floating rocks, and the lower screen of the AYN Thor.
**Games cannot run yet.** Our own small test programs can.

- **New:** the background is now rocks that float in different directions and slowly tumble. Every button nudges them
- **New:** handhelds with two screens show a card for the chosen game on the second screen, with buttons to touch. You can turn it off under "More"
- **Changed:** the home page: a large cover on the left with its name and state beside it, smaller covers after it, tabs under the app's name, and one bar of buttons
- **Changed:** buttons on the home page: A does the next step (Build, Run or Check game), Y opens the game's page, X opens More. Grid or shelf is now in the bar at the top, or the Select button
- **Fixed:** the chosen game was read twice when the app started

**Tested:** the new pages in an Android emulator on a PC, with a pretend second screen, buttons, touch, and made-up games and pictures.
**Not tested:** this version on a handheld, the real lower screen of the Thor, and how smooth it feels there.

How the home page is arranged, and the card on the second screen, follow ideas from Peanuts Native. The code is our own.

## 0.0.3 (build 7)

"Check game", a new home page, and our own font.
**Games cannot run yet.** Our own small test programs can.

- **New:** "Check game" lists everything a game needs that RocsU Native does not have yet: system functions of the Wii U, and unknown instructions. You can save or share the list. It holds names, addresses, counts and a fingerprint of the program, no game data
- **Changed:** a built game that cannot run yet now says so, and offers "Check game". Before, "Run" stopped with "ERROR: The program needs coreinit.OSGetCurrentThread, which does not exist yet"
- **New:** show your games as a grid or as a shelf (Y button). The app remembers your choice
- **New:** tabs with counts: All, Ready, Build needed, Cannot run yet (L and R buttons)
- **New:** the background takes on the color of the chosen game
- **New:** our own font, RocsU Cut, with cut corners like the stones. Letters it does not have, such as Japanese, use Android's font
- **Fixed:** the page now fits again when you turn the screen while the app is open

**Tested:** all tests on Linux; the new pages in an Android emulator on a PC, with buttons, touch, and made-up games and pictures.
**Not tested:** this version on a handheld, how smooth it feels there, and "Check game" on a real game.

The tabs, the change of view and the button bar follow the idea of Peanuts Native's home page. The code and the font are our own.

## 0.0.2-f (build 6)

Your games on a shelf.
**Games cannot run yet.** Our own small test programs can.

- **New:** the start page shows all your games as large covers. Flick through them with the D-pad or a finger
- **New:** covers and names come from your own game files. Nothing is downloaded. A game without a picture gets a cut stone as its cover
- **New:** "Add games": pick one game, and all games in the same folder come along. "More", then "Game folders" takes a folder off the shelf
- **New:** Build or Run right from the shelf. The stone waits next to the app's name, and grows into place when you open a game
- **Changed:** the app remembers what it read from a `.wua` file, so the shelf opens faster next time

**Tested:** all tests on Linux; the new pages in an Android emulator on a PC, with buttons, touch, and made-up games and pictures.
**Not tested:** this version on a handheld, how smooth it feels there, and covers from a real game.

The idea of a shelf of large covers comes from Peanuts Native. This one is written from scratch.

## 0.0.2-e (build 5)

Fixes building large games.
**Games cannot run yet.** Our own small test programs can.

- **Fixed:** "ERROR: a call is too far away" when building a game with more than 16 MB of code
- **Fixed:** a second limit behind it, when the translated code grows past 128 MB
- Games built with an older version must be built again

**Tested:** all tests on Linux, now also with programs of 18 and 31 MB of code, built and run as ARM64 code on a PC.
**Not tested:** this version on a handheld, and any real game.

## 0.0.2-d (build 4)

Opens `.wua` games, and everything on the screen now moves.
**Games cannot run yet.** Our own small test programs can.

- **Fixed:** a folder with `.wua` files was refused. RocsU Native now shows them in gold and opens them. If the file also has
  an update, the update's program is used
- **Fixed:** X, Y, the shoulder buttons and Start could select something or go back by accident
- Encrypted disc images (`.wud`, `.wux`) are shown and marked, with a message that says what to use instead
- The stone is a real 3D shape now. It sways, it glints, and **every button you press pushes it**
- The background moves: layers of blue stone slide past each other, and gold dust floats over them
- Pages slide in, buttons spring, lists glide, and a finished build throws gold sparks
- Uses the fastest refresh rate of your screen, such as 120 Hz
- To save battery, the movement rests after a minute without a button press, and while a program runs. It is off if you turned
  animations off in Android's settings

**Tested:** all tests on Linux, now also with `.wua` files made by the original tool and thousands of damaged ones. The screens
were tried with gamepad buttons in an Android emulator on a PC, where programs ran without the translated code.
**Not tested:** this version has not been run on a handheld yet. How smooth it is there is not measured. No real game was opened.

## 0.0.2-c (build 3)

RocsU Native has its real look, and the four steps every game will go through: pick, build, run and save a log.
**Games cannot run yet.** Our own small test programs can.

- A new design. Every game is a stone with its own shape and colour. It starts as a rough rock, is cut while the game is
  built, and ends as a finished gem
- Pick a game folder with a browser made for gamepads. Folders with a Wii U game in them are gold
- Build a program once, with real progress, and run it as often as you like
- Cancel a build or a running program at any time, and try again
- Save the log in Documents/RocsU Logs, or share it
- Clear messages for dumps that are still encrypted, disc images, and wrong folders
- "Get our test programs" puts two small Wii U programs of our own on your device, so you can try it all
- Everything works with only a gamepad: A selects, B goes back or cancels

**New permission:** Android's own folder picker cannot be finished with a gamepad, so RocsU Native asks once for file access.
It reads the games you pick, and only writes its own test programs and logs.

**Tested:** 0.0.2-b passed all its tests on an AYN Thor Max. The screens of this version were tried with gamepad buttons in
an Android emulator on a PC. There, programs ran without the translated code, because that needs an ARM64 device.
**Not tested:** this version has not been run on a handheld yet.

## 0.0.2-b (build 2)

The app can now test the whole translator on your device. It still **cannot open or play games**.

- New "Run all tests" button. It runs the same tests we use on Linux, and shows each result
- It translates and runs a small Wii U program of our own, and checks that the answer is the same as on Linux
- If a test crashes, the app stays open and the report says which test it was
- The report can be shared as text when all tests are done

**Important:** if you have 0.0.2-a, uninstall it first. It had a temporary signature. From this version on, updates
install normally.

**Tested:** 0.0.2-a passed on an AYN Thor Max, so Android does let the app run code it makes. All tests in this version pass on Linux,
where a program imitates an ARM64 chip.
**Not tested:** this version has not been run on a handheld yet.

## 0.0.2-a (build 1)

The first Android app. It is a small test, and it **cannot open or play games yet**.

- Shows your device, chip, Android version, memory, graphics chip and Vulkan version
- Checks if Android lets the app run code that it made itself. RocsU Native cannot work without this
- "Share this report" button, so you can send your result
- If the check makes the app close, the app tells you the next time you open it

**Tested:** the same check passes on Linux, where a program imitates an ARM64 chip.
**Not tested:** the app itself has not been run on a handheld yet.

## 0.0.1 (no app)

The core of the project, tested on Linux only. There was no download for this version.

- Reads Wii U program files
- Translates PowerPC code into ARM64 code, saves it and runs it
- Runs a small Wii U test program of our own, with the right result
