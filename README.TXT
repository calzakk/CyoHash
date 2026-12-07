===============================================================================
CyoHash
https://github.com/JSPadilla/CyoHashv2
Original project: https://github.com/calzakk/CyoHash

Copyright (c) Graham Bull. All rights reserved.
===============================================================================

Version 2.7.0.0
Build date: 5 November 2026
Original creator: Graham Bull
Contributor: J.S. Padilla
Current build notes: BUILD_NOTES_v2.7.0.txt

-------------------------------------------------------------------------------
1. License
-------------------------------------------------------------------------------

CyoHash is made available under the terms of the Berkeley Software
Distribution (BSD) licence, as detailed in LICENSE.TXT. This allows you
complete freedom to use and distribute the code in source and/or binary form,
as long as you respect the original copyright.

-------------------------------------------------------------------------------
2. Building
-------------------------------------------------------------------------------

CyoHash uses Visual Studio with the MSVC v145 toolset, ATL C++ components,
and a current Windows 10/11 SDK. The release installer targets x64 Windows.
The installer is built using NSIS (http://nsis.sourceforge.net/Download).

1. Build the solution:

Load the source\CyoHash.sln solution file into Visual Studio and perform a
Release | x64 build. This builds the x64 main application and shell extension
and the Win32 installer plugin required by NSIS. The application also supports
a separate Win32 build, but the installer packages x64 binaries only.

2. Build the installer:

After building the solution, simply right-click the installer file
(ie. install\CyoHash.nsi) and select 'Compile NSIS Script' to build the
installer executable. Alternatively, drag the .nsi file into the NSIS Compiler
(MakeNSISW).

-------------------------------------------------------------------------------
3. Usage
-------------------------------------------------------------------------------

After installing, simply access CyoHash by right-clicking a file and selecting
a hash function from the CyoHash context menu.

-------------------------------------------------------------------------------
4. Release Notes
-------------------------------------------------------------------------------

2.7.0 - Folder hashing
- Choose folders and an algorithm from File > Hash Folder(s), or use the
  top-level and recursive Windows Explorer folder commands.
- Scans record skipped entries, errors, and detectable file changes.
  Pause or cancel while retaining completed results. Export folder scan
  settings, totals, and exceptions with the forensic PDF. Scan details
  lists each skipped path and reason in the app.
- The PDF includes a combined scan summary, hierarchical source paths,
  per-scan details for multiple scans, and paginated tables for skipped
  entries. File totals reconcile as Found minus Processed equals Exceptions.
- See BUILD_NOTES_v2.7.0.txt for build and test instructions.

2.6.1 - 5 November 2026 build
- Aligned results-table column dividers with their headings.
- Added content-based sizing for results, hash details, file selection, and
  forensic report metadata dialogs, bounded by the monitor work area.
- Long detail paths are selectable and scrollable.
- Updated executable, shell extension, PDF metadata, and x64 installer versions.
- See BUILD_NOTES_v2.6.1.txt for build instructions and validation status.

2.6.0
- Added forensic PDF reporting with case/examiner metadata, timestamps,
  file sizes, numbered source paths, duplicate-hash colors, and report sorting.
- Added menu-bar access, persistent column widths, matching-hash selection,
  and modeless hash-detail windows.

2.4.0 - 6th October 2019
- Added new 'Always on top' menu item.
- Ability to export all hashes to a file (JSON, CSV, or text).

2.3.0 - 15th February 2017
- Ability to hash all files in a folder.

2.2.0 - 13th September 2015
- Ability to sort items by pathname, algorithm, or hash value.
- Ability to recalculate a file's hash; for example, if the file has changed.
- Additional Explorer option that lists the last hashing algorithm used.

2.1.0 - 19th October 2013
- Ability to highlight multiple files; context menu operates on all selected files.
- Ability to select multiple files in the browse dialog.
- Added Ctrl+A keyboard shortcut to select all files in the list.
- Added an About box.

2.0.1 - 27th April 2013
- Attempt to improve stability when hashing multiple files simultaneously.
- Added ability to drag files into the dialog.
- The dialog now handles the Delete and Menu keys.
- Hash File and Clear All now always available regardless of what's right-clicked.

2.0.0 - 13th April 2013
- New dialog for showing multiple hashes simultaneously.

1.0.11 - 15th March 2012
- Added ability to minimize the dialog.

1.0.10 - 2nd March 2012
- Added ability to pause hashing.

1.0.9 - 23rd December 2011
- Multiple files can now be selected and hashed simultaneously.
- Pasted hashes are now trimmed before they're compared to the calculated hash.
- Added VS2010 solution and projects.

1.0.8 - 30th May 2011
- Added ability to hash using SHA256, SHA384, and SHA512 algorithms
  (requires Windows XP SP3 or newer).

1.0.7 - 4th August 2010
- Added ability to paste a hash into a textbox for easy validation.
- An icon is now displayed in the Windows Explorer context menu (Vista+).

1.0.6 - 29th May 2010
- Added ability to display SHA1 hashes with a base32 encoding.
- Fixed issue in which the window isn't always topmost.

1.0.5 - 2nd March 2010
- Consolidated the separate x86 and x64 installers into one installer.

1.0.4 - 3rd February 2010
- New standalone executable that implements the windowing functionality
  instead of it all being done within the shell extension dll.

1.0.3 - 1st September 2009
- First release on sourceforge.net.
