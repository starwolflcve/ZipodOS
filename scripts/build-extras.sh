#!/usr/bin/env bash
# Compile en statique les outils absents de BusyBox : ncurses (bibliothèque),
# nano (éditeur de texte) et htop (moniteur de processus), et les
# bibliothèques des programmes d'ipodOS (libsbc pour le Bluetooth).
# Résultat installé dans $BUILD/extras, copié ensuite dans le rootfs.
. "$(dirname "$0")/lib.sh"

SYSROOT="$BUILD/sysroot"     # bibliothèques et en-têtes pour la cible
EXTRAS="$BUILD/extras"       # ce qui part dans le rootfs
HOST=${CROSS_COMPILE%-}
BUILD_TRIPLET=$(gcc -dumpmachine)

DEPS_CFLAGS="-Os -I$SYSROOT/usr/include -I$SYSROOT/usr/include/ncursesw"
DEPS_LDFLAGS="-L$SYSROOT/usr/lib -static"

# --- ncurses -----------------------------------------------------------------
if [ ! -f "$SYSROOT/usr/lib/libncursesw.a" ]; then
    src="$BUILD/ncurses-$NCURSES_VERSION"
    fetch_extract "https://ftp.gnu.org/gnu/ncurses/ncurses-$NCURSES_VERSION.tar.gz" "$src"
    log "Compilation de ncurses"
    (
        cd "$src"
        # La base terminfo n'est pas installée ici : build-rootfs.sh copie
        # quelques entrées (linux, xterm, vt102…) dans /usr/share/terminfo.
        ./configure --host="$HOST" --build="$BUILD_TRIPLET" --prefix=/usr \
            --with-build-cc=gcc --without-shared --without-debug \
            --without-ada --without-cxx --without-cxx-binding \
            --without-manpages --without-progs --without-tests \
            --enable-widec --disable-db-install \
            --with-default-terminfo-dir=/usr/share/terminfo \
            --with-terminfo-dirs=/usr/share/terminfo >/dev/null
        make -j"$JOBS" >/dev/null
        make DESTDIR="$SYSROOT" install >/dev/null
    )
fi

# --- nano --------------------------------------------------------------------
if [ ! -x "$EXTRAS/usr/bin/nano" ]; then
    src="$BUILD/nano-$NANO_VERSION"
    fetch_extract "https://www.nano-editor.org/dist/v${NANO_VERSION%%.*}/nano-$NANO_VERSION.tar.xz" "$src"
    log "Compilation de nano"
    (
        cd "$src"
        ./configure --host="$HOST" --build="$BUILD_TRIPLET" --prefix=/usr \
            --sysconfdir=/etc --disable-nls --disable-libmagic \
            PKG_CONFIG=false CPPFLAGS="$DEPS_CFLAGS" LDFLAGS="$DEPS_LDFLAGS" >/dev/null
        make -j"$JOBS" >/dev/null
        make DESTDIR="$EXTRAS" install-strip >/dev/null
    )
fi

# --- htop --------------------------------------------------------------------
if [ ! -x "$EXTRAS/usr/bin/htop" ]; then
    src="$BUILD/htop-$HTOP_VERSION"
    fetch_extract "https://github.com/htop-dev/htop/releases/download/$HTOP_VERSION/htop-$HTOP_VERSION.tar.xz" "$src"
    log "Compilation de htop"
    (
        cd "$src"
        ./configure --host="$HOST" --build="$BUILD_TRIPLET" --prefix=/usr \
            --enable-static --disable-sensors \
            HTOP_NCURSESW_CONFIG_SCRIPT=false PKG_CONFIG=false \
            CPPFLAGS="$DEPS_CFLAGS" LDFLAGS="$DEPS_LDFLAGS" >/dev/null
        make -j"$JOBS" >/dev/null
        make DESTDIR="$EXTRAS" install-strip >/dev/null
    )
fi

# --- xz (compression ; celui de BusyBox ne sait que décompresser) -------------
if [ ! -x "$EXTRAS/usr/bin/xz" ]; then
    src="$BUILD/xz-$XZ_VERSION"
    fetch_extract "https://github.com/tukaani-project/xz/releases/download/v$XZ_VERSION/xz-$XZ_VERSION.tar.xz" "$src"
    log "Compilation de xz"
    (
        cd "$src"
        ./configure --host="$HOST" --build="$BUILD_TRIPLET" --prefix=/usr \
            --disable-shared --enable-static --disable-nls --disable-doc \
            --disable-scripts --disable-lzmadec --disable-lzmainfo --disable-xzdec >/dev/null
        make -j"$JOBS" LDFLAGS=-all-static >/dev/null
        install -D -m 0755 src/xz/xz "$EXTRAS/usr/bin/xz"
        "${CROSS_COMPILE}strip" "$EXTRAS/usr/bin/xz"
        for l in unxz xzcat lzma unlzma lzcat; do ln -sf xz "$EXTRAS/usr/bin/$l"; done
    )
fi

# --- e2fsprogs (mkfs.ext4, e2fsck, tune2fs, resize2fs) -----------------------
if [ ! -x "$EXTRAS/sbin/mke2fs" ]; then
    src="$BUILD/e2fsprogs-$E2FSPROGS_VERSION"
    fetch_extract "https://mirrors.edge.kernel.org/pub/linux/kernel/people/tytso/e2fsprogs/v$E2FSPROGS_VERSION/e2fsprogs-$E2FSPROGS_VERSION.tar.xz" "$src"
    log "Compilation de e2fsprogs"
    (
        cd "$src"
        ./configure --host="$HOST" --build="$BUILD_TRIPLET" --prefix=/usr \
            --disable-nls --disable-elf-shlibs --disable-fuse2fs --disable-uuidd \
            --disable-e2initrd-helper --disable-fsck --without-libarchive \
            PKG_CONFIG=false LDFLAGS=-static >/dev/null
        make -j"$JOBS" libs progs >/dev/null 2>&1 || make libs progs   # relance verbeuse en cas d'erreur
        install -D -m 0755 misc/mke2fs     "$EXTRAS/sbin/mke2fs"
        install -D -m 0755 e2fsck/e2fsck   "$EXTRAS/sbin/e2fsck"
        install -D -m 0755 misc/tune2fs    "$EXTRAS/sbin/tune2fs"
        install -D -m 0755 resize/resize2fs "$EXTRAS/sbin/resize2fs"
        install -D -m 0644 misc/mke2fs.conf "$EXTRAS/etc/mke2fs.conf"
        "${CROSS_COMPILE}strip" "$EXTRAS"/sbin/{mke2fs,e2fsck,tune2fs,resize2fs}
        for v in 2 3 4; do
            ln -sf mke2fs "$EXTRAS/sbin/mkfs.ext$v"
            ln -sf e2fsck "$EXTRAS/sbin/fsck.ext$v"
        done
        ln -sf tune2fs "$EXTRAS/sbin/e2label"
    )
fi

# --- libsbc (codec SBC du Bluetooth, pour zbt ; bibliothèque seule) -------------
if [ ! -f "$SYSROOT/usr/lib/libsbc.a" ]; then
    src="$BUILD/sbc-$SBC_VERSION"
    fetch_extract "https://www.kernel.org/pub/linux/bluetooth/sbc-$SBC_VERSION.tar.xz" "$src"
    log "Compilation de libsbc"
    (
        cd "$src"
        ./configure --host="$HOST" --build="$BUILD_TRIPLET" --prefix=/usr \
            --disable-shared --enable-static --disable-tools --disable-tester \
            CFLAGS=-O2 >/dev/null
        make -j"$JOBS" >/dev/null
        make DESTDIR="$SYSROOT" install >/dev/null
    )
fi

# On ne garde que l'utile (pas de pages man ni d'icônes de bureau)
rm -rf "$EXTRAS/usr/share/man" "$EXTRAS/usr/share/doc" "$EXTRAS/usr/share/info" \
       "$EXTRAS/usr/share/applications" "$EXTRAS/usr/share/icons" "$EXTRAS/usr/share/pixmaps"

log "Outils supplémentaires prêts : $(ls "$EXTRAS/usr/bin" "$EXTRAS/sbin" | grep -v : | tr '\n' ' ')"
