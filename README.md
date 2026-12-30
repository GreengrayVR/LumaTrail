# LumaTrail

LumaTrail is a cursor utility for Windows 10 x64. It gives the pointer a glowing white center and a fading violet trail with a blue edge. The dot marks the click point. A ring appears over links, and Windows still shows its usual text, resize and busy pointers by default.

![LumaTrail preview showing a white dot and a curved violet trail](docs/preview.png)

## Build and run

Install Visual Studio 2022 or Build Tools for Visual Studio 2022 with **Desktop development with C++** and a Windows SDK. From the repository root, run the build script and launch the app in PowerShell.

```powershell
.\Build.cmd
.\build\LumaTrail.exe
```

The build runs the renderer checks and generates the app, icon and preview files under `build`. Use `.\Build.cmd checks` to run just the renderer checks.

## Using the app

Click or right-click the purple icon near the taskbar clock. If it is under the up arrow, you can drag the icon out to keep it visible. Opening LumaTrail again also opens the menu.

| Menu item | What it does |
| --- | --- |
| Pause LumaTrail | Restores the saved Windows pointers and turns off the trail until you resume. |
| Dot size | Changes the size of the dot and the width of the trail. Medium is the default. |
| Trail length | Sets the fade time to 100, 180, 285 or 400 milliseconds. Medium is 180 milliseconds. |
| Color | Chooses Violet, Aqua or Rose. |
| Pointer | Selects the dot on arrows and links, adds the dot over text, or uses your Windows pointer with the trail. |
| Start with Windows | Adds or removes the current user's Startup shortcut. |
| Exit LumaTrail | Restores the saved pointers and closes both processes. The startup setting stays as you left it. |

## How it works

Windows draws the dot as a native system cursor. LumaTrail smooths a short history of screen coordinates in memory. Each display has a fixed click-through overlay, and the app updates the area covered by the previous and current trail. Timing follows the refresh rate of the display under the pointer. [Windows cursor API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setsystemcursor) · [Layered window updates](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-updatelayeredwindowinfo)

The Windows 10 Start menu can cover the desktop overlay. LumaTrail checks the [window under the pointer](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-windowfrompoint) to find the tiles even when Windows Search has keyboard focus. In both dot modes it draws the ribbon and dot together in the native cursor over Start. The click point stays at the center of the dot. The fade time stays the same, with a 448-pixel path limit over Start to keep cursor images small during fast swipes. The regular overlay takes over when the tail clears the menu or Start closes. **Windows pointer with trail** uses the desktop overlay everywhere, so Start can still cover it.

On fast swipes a short extension helps the trail reach the dot between display refreshes. The dot always follows the system pointer. The trail can still lag behind it during fast motion or heavy load. Windows can keep a game's custom cursor or an app's own pointer. The trail stops when Windows hides the cursor and may be absent in exclusive fullscreen.

A helper process waits for LumaTrail to close. If the app crashes with the dot still applied, the helper reloads the saved pointer scheme. If both processes are forcibly stopped, open and exit LumaTrail again to restore the pointers. [Windows system parameters API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-systemparametersinfow)

## Startup and removal

Keep the executable in a stable location if you enable **Start with Windows**. To remove the app, uncheck **Start with Windows**, choose **Exit LumaTrail**, and delete the executable and any shortcuts you created. Preferences are stored in `HKCU\Software\LumaTrail`.

## Diagnostics

* **Checks.exe** tests native cursor hotspots, Start menu ribbon images, expiry, clipping, swipe behavior, slow diagonals, sharp reversals and rendering cost on synthetic paths. It generates the icon and previews, including a tight turn at the Small size at 125% scaling.
* **DesktopChecks.exe** reports tray, layer and cursor status. The **--draw** argument checks that the overlay stays fixed during a moving 400 ms trail, hides at rest and resumes. It measures offscreen drawing and submission times, excluding input and display latency.
* **DesktopChecks.exe --start** checks the live cursor over Start. With LumaTrail running in a dot mode, start the check, open the Windows 10 Start menu and move the dot across the tiles within 30 seconds. The test reads the dot and trail pixels from the cursor image.
* **DesktopChecks.exe --exit-via-menu** explicitly opens the running app's menu and exercises its Exit command. It closes the running instance.
