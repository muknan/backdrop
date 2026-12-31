// The details Windows shows for both programs; NAME and FILE are set by the file that includes this.
#include <winver.h>
VS_VERSION_INFO VERSIONINFO
FILEVERSION 0,2,0,0
PRODUCTVERSION 0,2,0,0
FILEOS VOS_NT_WINDOWS32
FILETYPE VFT_APP
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904b0"
    BEGIN
      VALUE "FileDescription", NAME
      VALUE "FileVersion", "0.2.0"
      VALUE "ProductName", "Backdrop"
      VALUE "ProductVersion", "0.2.0"
      VALUE "OriginalFilename", FILE
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
