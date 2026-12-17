# BPTView

BPTView is a lightweight, portable photo viewer and editor for Windows 10 (x64).

[Download BPTView.exe from GitHub Releases](https://github.com/Dreadrith/BPTView/releases) and run it. No installation required.

## View and browse

| Feature | Controls |
| --- | --- |
| Open a photo | Press `Ctrl+O`, drop a file onto the window, or use **Open with** in File Explorer. |
| Browse the folder | Use `←` and `→` or the on-screen arrows. The toolbar shows your position in the folder when space allows. |
| Zoom | Scroll the mouse wheel over the image or press `+` or `-`. |
| Smooth zoom | Hold the right mouse button and drag up to zoom in or down to zoom out around the point where you started. |
| Pan | Drag a zoomed-in image with the left mouse button. |
| Fit or view at 100% | Press `0` to fit or `1` for actual size. Double-click to switch between them. |
| Fullscreen | Press `F` to fit the whole image to the screen. Press `F` or `Esc` to return. |
| Toolbar | Hover for tips. Use `Tab` or `Shift+Tab` to move between buttons and `Enter` to activate one. |

BPTView applies the camera’s orientation and shows the image dimensions in the title bar. It opens JPEG, PNG, BMP, TIFF, GIF, WebP, HEIC, HEIF and AVIF files. Some formats require a Windows image codec.

## Animated GIFs

GIFs play automatically and keep playing while you pan or zoom. Press `Space` to pause or resume. While paused, the toolbar shows the current frame and total frame count. Drag the slider to find a frame or step through frames with the frame buttons, `,` and `.`, or `←` and `→` when the slider has focus.

Press `Ctrl+C` to copy the current frame as a still image. GIF editing and saving are unavailable.

## Edit photos

| Feature | Controls |
| --- | --- |
| Rotate | Press `R` for 90° clockwise or `Shift+R` for counterclockwise. |
| Crop | Press `C`. Drag to select, move or resize the crop. Check its pixel dimensions or reset it. Press `Enter` to apply or `Esc` to cancel outside fullscreen. |
| Crop proportions | Choose Freeform or one of 13 presets, including 1:1, 16:9 and 9:16. Hold `Alt` while resizing in Freeform to keep the current proportions. |
| Undo and redo | Press `Ctrl+Z` to undo and `Ctrl+Y` or `Ctrl+Shift+Z` to redo. Drawing, cropping and rotation share one history. A new edit clears redo. Saving or opening a photo clears both. |

## Draw and add text

Press `D` to open the drawing tools. Choose **Done** or press `D` again to return to viewing.

- **Pen, line, and arrow** — Draw freehand or drag between two points. Choose a line thickness from 1 to 64 px.
- **Rectangle and ellipse** — Drag between opposite corners. Choose the outline color and thickness, then a separate fill color or **No fill**.
- **Text** — Select the **T** tool and click the photo. Type one line or paste it with `Ctrl+V`. Adjust the size and color while typing. Press `Enter` to finish or `Esc` to cancel.
- **Colors** — Choose from 20 swatches or the last eight colors used in this session. For a custom color, drag the hue strip and the saturation and brightness selector, or enter a hex value such as `#FF892E`.

## Copy and save

- **Copy** with `Ctrl+C` to paste the full-resolution edited image into another app without saving. During cropping, this copies just the selection.
- **Save a copy** with `Ctrl+S` after finishing your edits. Choose PNG, JPEG, BMP or TIFF. BPTView prompts you before leaving a photo with unsaved edits.
- **Replace original** from the save menu for single-frame photos in those four formats. Saved images omit the original metadata, and JPEGs are recompressed.

Made entirely with **GPT-6.3 Astra**.
