CC      ?= gcc
CFLAGS  ?= -Os -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections
LDFLAGS ?= -Wl,--gc-sections
VERSION  = 0.1.9
APPDIR   = /usr/share/APPLaunch
OBJ      = src/main.o src/term.o src/fb.o src/input.o src/clip.o src/qr.o src/http.o src/fonts.o src/vnime.o

zeroterm: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) -ldl -lutil
	strip $@

src/%.o: src/%.c src/zt.h src/vnime.h src/vnkeys.h
	$(CC) $(CFLAGS) -c -o $@ $<

src/http.o: src/page.h

src/page.h: src/page.html
	python3 -c 'import sys; d=open("src/page.html","rb").read(); print("static const char zt_page[] = {" + ",".join(str(b) for b in d) + ",0};")' > $@

# Needs python3-pil and console-setup fonts; the result is kept in the tree.
src/fonts.c:
	python3 tools/mkfont.py $@

install: zeroterm
	install -D -m 755 zeroterm $(DESTDIR)$(APPDIR)/bin/zeroterm
	install -D -m 644 assets/zeroterm.desktop $(DESTDIR)$(APPDIR)/applications/zeroterm.desktop
	install -D -m 644 assets/zeroterm.png $(DESTDIR)$(APPDIR)/share/images/zeroterm.png
	install -d $(DESTDIR)/usr/share/zeroterm
	install -m 644 data/wide-*.bin $(DESTDIR)/usr/share/zeroterm/
	install -d $(DESTDIR)/usr/bin
	ln -sf $(APPDIR)/bin/zeroterm $(DESTDIR)/usr/bin/zeroterm
	ln -sf $(APPDIR)/bin/zeroterm $(DESTDIR)/usr/bin/ztcopy
	ln -sf $(APPDIR)/bin/zeroterm $(DESTDIR)/usr/bin/ztpaste
	ln -sf $(APPDIR)/bin/zeroterm $(DESTDIR)/usr/bin/ztopen

uninstall:
	rm -f $(APPDIR)/bin/zeroterm $(APPDIR)/applications/zeroterm.desktop \
	      $(APPDIR)/share/images/zeroterm.png /usr/bin/zeroterm /usr/share/zeroterm/wide-*.bin /usr/bin/ztcopy /usr/bin/ztpaste /usr/bin/ztopen

deb: zeroterm
	rm -rf build/deb
	$(MAKE) install DESTDIR=build/deb
	install -d build/deb/DEBIAN
	printf 'Package: zeroterm\nVersion: $(VERSION)\nArchitecture: arm64\nMaintainer: zeroterm\nDepends: libc6, libqrencode4\nSection: utils\nPriority: optional\nDescription: Tiny framebuffer terminal for the M5 CardputerZero\n Terminal with adjustable font size, select/copy/paste and a QR-linked\n web page for managing the clipboard from a phone.\n' > build/deb/DEBIAN/control
	dpkg-deb -Zgzip --build --root-owner-group build/deb zeroterm_$(VERSION)_arm64.deb

clean:
	rm -f zeroterm src/*.o src/page.h
	rm -rf build

.PHONY: install uninstall deb clean
