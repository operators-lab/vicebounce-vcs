CC = x86_64-w64-mingw32-gcc
vicebounce.dll: src/vicebounce.c src/beat.h src/cars.h
	$(CC) -O2 -Wall -shared -static -Ithird_party/loader -o $@ src/vicebounce.c -Wl,--kill-at -ld3d9 -lole32 -luser32 -lcomdlg32 -lwinmm -lmfplat -lmfreadwrite -lmfuuid
