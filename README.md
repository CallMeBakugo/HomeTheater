# HomeTheater

![HomeTheater playing a track from a Jellyfin music library](docs/library.webp)

HomeTheater is a native Linux player for Jellyfin, podcasts, and Audiobookshelf, built with Qt Quick and libmpv. Movies, episodes, subtitles, and music play inside one window. Album playback continues while you browse.

Upgrading from Stillwave carries over your saved login, server addresses, and playback preferences. The old `stillwave` command also opens HomeTheater.

## Connect

Enter your Jellyfin server’s HTTPS address, including its base path if it has one. On Omarchy, HomeTheater can prefill the address from an existing Jellyfin web app launcher. Choose **Get a code** and approve it under **Quick Connect** on a signed-in Jellyfin device, or choose **Password**.

A single reachable HTTPS address works at home and away. If you have a separate local endpoint, enter it under **LAN settings** before signing in. HomeTheater pairs with the main address first. On subsequent sign-ins it tries the LAN address, verifies the Jellyfin server ID, and falls back to the main address when needed. A change of network during a stream may require reopening the app and resuming playback.

**Remember me** saves the session token in the desktop keyring. The password is used for sign-in only. Playback uses temporary loopback URLs. HomeTheater sends the Jellyfin session token to its configured server in a request header for streams, HLS segments and external subtitles. When the keyring is unavailable, the current session still works.

The bottom of the sidebar lists your Jellyfin, Audiobookshelf, and NextPod sync accounts. Select a connected account to see its settings, or choose **Sign in** under a service to connect it.

## Playback

Choose a library or search across the server. Each category and search opens as a single scrollable list with all matching titles. Open a movie or episode to see its description and play or resume it. On a season page, **Play season** starts at episode one and **Continue season** starts at the first unwatched episode. Playing or resuming an individual episode also queues the rest of its season. **Stop** clears the queue. A checkmark on a movie or episode means Jellyfin has recorded it as watched for your account. Open its details to change that status manually.

On Home, **Continue watching** resumes partially watched titles. Use a title’s **⋯ → Remove from Continue Watching** to hide it on this device. Jellyfin keeps your resume point and watched status. Playing the title again, or changing its position on another device, brings it back when it qualifies for Continue Watching.

**Next Up** plays the next unwatched episode of a series you’ve started and queues the rest of its season. To hide a suggested episode for your account on this device, choose **⋯ → Remove from Next Up** on its card, or **Remove from Next Up** on the featured episode. The episode stays available in its season with its watched status and resume point intact. Other episodes from the series can still appear.

During a marked intro or outro, **Skip intro** or **Skip credits** jumps to the end of that segment. During episode credits, HomeTheater shows the next queued episode and lets you **Play next** immediately or **Stop after this episode**. These controls appear when your Jellyfin server provides media segment markers.

Open a music library and switch between **Artists**, **Albums**, and **All Songs**. HomeTheater remembers your view. Choose an artist for their songs in album order, or use **All Songs** to browse alphabetically by title. Select a song to play it and queue the following songs in that list. Use the **⋯** on a track or album to **Play next** or **Add to queue**. Open **Queue** in the playback bar to reorder or remove upcoming tracks. Linux media keys and MPRIS desktop controls can pause, resume, and change tracks and display the current title and artist.

**Library** returns to browsing during video playback. **Watch** brings the picture back.

**Tracks** selects audio or subtitles. **Account → Streaming quality** sets the bitrate preference for the next stream. Original quality prefers direct playback, and Jellyfin can transcode when needed. Progress is reported to the server during playback and when playback stops.

| Key | Action |
| --- | --- |
| Space | Play or pause |
| Left / Right | Seek back or forward ten seconds in a podcast or the video player |
| F | Toggle full screen in video |
| Esc | Leave full screen or return to the library |
| Ctrl+K | Search |
| ? | Show shortcuts |
| Q | Quit |

## Podcasts

Open **Podcasts** from the left sidebar. **Add feed** accepts HTTPS RSS and Atom feeds, including personal feed URLs and optional HTTP Basic credentials. **Inbox** starts with each show's three newest episodes. **Shows** keeps the full episode list, notes, refresh status, and archive and unsubscribe controls.

In the Inbox, open an episode’s **⋯** menu and choose **Remove from Inbox** to dismiss it on this device. You can still find it under **Shows**, with its playback position, download, and queue entry preserved.

While listening to a podcast, press **←** or **→** to move back or forward ten seconds. The **−10 s** and **+10 s** buttons beside the scrub bar also work while paused.

Choose an episode to stream or resume. Its menu offers **Show notes**, **Play next**, **Add to queue**, and **Download**. Downloads join the podcast queue and play from disk first. You can change the queue order, delete a local copy while keeping progress, or mark an episode played. Finishing an episode clears it from the inbox and queue and removes its local audio. Podcasts keep their own queue. If you switch from music to a podcast, **⋯ → Resume music queue** returns to the interrupted music session.

**⋯ → Offline mode** uses downloaded episodes. **Refresh feeds** checks for new episodes and syncs listening history with your connected NextPod account. Episodes finished on another device leave the Inbox. Partially played episodes keep their resume position. While HomeTheater is open and online, it checks feeds about every four hours. Enable **Auto-download** inside a show to fill up to three download slots on a connection the desktop identifies as unmetered. The menu also supports OPML subscriptions and compatible AntennaPod SQLite exports with subscriptions, played flags and resume positions.

### Sync with MyMedia and NextPod

Enable **GPodderSync** on your Nextcloud and create an app password in your Nextcloud account’s security settings. In **Podcasts → ⋯ → NextPod sync settings**, enter the same HTTPS Nextcloud base URL and username used by MyMedia, including any installation subpath, and the app password. Select **Connect and sync**. HomeTheater stores passwords in the desktop Secret Service keyring.

Subscriptions (including private feed URLs), played status and episode positions sync in both directions. HomeTheater syncs when you connect, finish an episode, mark it played or unplayed, choose **Refresh feeds** or **Sync now**, and about hourly while the app is open and online. Offline edits wait for a successful sync. Audio files, queue order and inbox management are local to the device.

## Audiobooks

Open **Audiobooks** in the left sidebar below **Podcasts** and choose **Connect Audiobookshelf**. Enter the address where you reach the server in your browser, including the exposed Docker port or reverse-proxy path, then sign in with your Audiobookshelf username and password. Use HTTPS for remote access. A private LAN IP, localhost, or a local network name can use HTTP. The desktop keyring stores the session credentials. You can use Audiobooks independently of Jellyfin.

**All books** includes the audio titles in your Audiobookshelf libraries. Search by title, author, or library. Choose **Play** to stream, or **Download** to keep a copy. The first download asks for a folder. **Download folder** changes the destination for future downloads. **On this device** shows saved copies. Choose **Remove** to delete a local copy and keep its listening history.

Multi-file books play on a single timeline. HomeTheater remembers the position and marks a book finished at the end. Listening progress syncs with Audiobookshelf when you open the tab, periodically while it is in use, and when you stop playback. Use **Sync** to refresh the catalog and progress immediately. Downloaded books play offline, and offline progress is saved across restarts and synced when the server becomes reachable.

## Build

On Arch Linux, install Qt 6 base, declarative, SVG, Wayland, qtkeychain-qt6, mpv, libsecret, python-requests, python-feedparser and the standard C++ build tools. Run `bin/build` and open `build/hometheater`. `bin/install` builds and installs the Arch package.

## Integration tests

The test in `tests/smoke.cpp` drives the real sign-in screen, browses a disposable loopback Jellyfin server, renders and seeks video, verifies subtitle enumeration and saved progress, tests bandwidth-limited HLS, plays two consecutive album tracks, and authorizes Quick Connect. It uses temporary application settings. A Wayland run also checks the video pixels.

The fixture expects a user named `studio`, a movie starting with “Signal Coast” over 3 Mbps with a sidecar subtitle, and a music album with at least two short tracks. Its resume threshold must permit a stop at eight seconds. Set `HOMETHEATER_TEST_SERVER` and `HOMETHEATER_TEST_PASSWORD` for the disposable instance and run `bin/test`. For keyring and route restoration tests, use a separate D-Bus session and a disposable unlocked Secret Service keyring with `HOMETHEATER_TEST_KEYRING=1`.

Set `HOMETHEATER_TEST_SEASON=1` to exercise season playback and watched-state changes in the disposable account. The fixture uses a series with three short episodes in season one and one in season two.

Set `HOMETHEATER_TEST_DESKTOP=1` in a private D-Bus session to check MPRIS, queue editing, Next Up, and skip controls. This uses the same season fixture, with intro and outro markers on its five-second episodes, plus an album with two tracks by Juniper.

Set `HOMETHEATER_TEST_CATALOG=1` with 129 fixture movies, 125 of which match “ZZ Catalog”, to exercise complete category and search results, refresh, and back navigation.

Set `HOMETHEATER_TEST_MUSIC_VIEWS=1` with Low Tide by Juniper and Waterline by Zinnia in Music, and Archive by Juniper in Other Music, to check the view switches, library scope, and song playback order.

Run `python tests/test_podcasts.py` for the two-client HTTPS sync test and `QT_QPA_PLATFORM=offscreen bin/test podcastPlayback` for offline playback through the Qt interface. The HTTPS fixture uses OpenSSL and a disposable keyring substitute.

For the audiobook integration test, set `HOMETHEATER_TEST_ABS` to a disposable loopback Audiobookshelf server and `HOMETHEATER_TEST_ABS_PASSWORD` to its `reader` password. Use a temporary unlocked Secret Service keyring. The fixture has two books, including “The Night Crossing” with two 75-second tracks. Run `QT_QPA_PLATFORM=offscreen bin/test audiobookPlayback` to check streaming, seeking, offline copies, completion, and removal.
