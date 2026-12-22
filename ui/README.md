# Aurora-7 Cockpit

The cockpit is an optional Windows presentation layer for the Aurora-7 xv6
project. It uses Pygame and procedural drawing only, so there are no images,
fonts, or media files to carry to the demonstration.

```powershell
py -m pip install -r ui/requirements.txt
py ui/dashboard.py
```

Press `Esc` to close it. The display intentionally labels its scheduling
policy and telemetry so it can be used as the final visual moment after the
real xv6 demonstration.
