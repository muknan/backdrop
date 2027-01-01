// The details Windows shows for all the programs; NAME and FILE are set by the file that includes this.
// Not called .h: the resource compiler skips everything in those.
#include <winver.h>
#include "version.h"
VS_VERSION_INFO VERSIONINFO
FILEVERSION VERSION_NUMBERS
PRODUCTVERSION VERSION_NUMBERS
FILEOS VOS_NT_WINDOWS32
FILETYPE VFT_APP
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904b0"
    BEGIN
      VALUE "FileDescription", NAME
      VALUE "FileVersion", VERSION
      VALUE "ProductName", "Backdrop"
      VALUE "ProductVersion", VERSION
      VALUE "OriginalFilename", FILE
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
