windres app.rc -O coff -o app.res
gcc -Os -s -municode -mwindows -o Timelapse.exe timelapse.c app.res -lgdiplus -lole32 -lshell32 -luuid -ladvapi32 -lwinmm -ldwmapi -luxtheme
