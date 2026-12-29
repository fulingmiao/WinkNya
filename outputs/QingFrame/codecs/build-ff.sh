#!/usr/bin/env bash
set -e
export PATH="$(dirname "$(command -v cl)"):$PWD/usr/bin:/usr/bin:/mingw64/bin:$PATH"
command -v cl link make nasm
export INCDIR="$(cygpath -m "$PWD/stage/include")"
mkdir -p ff-media
cd ff-media
if [ "$1" != "make" ]; then
# A localized installation of cl.exe emits the target before the vendor.
sed 's/\^Microsoft/Microsoft/g' ../ffmpeg-9.1/configure > ../ffmpeg-9.1/configure-local
bash ../ffmpeg-9.1/configure-local --toolchain=msvc --arch=x86_64 --target-os=win32 --prefix=../stage \
  --pkg-config=../pkg-lite --enable-static --disable-shared --disable-autodetect --disable-debug --disable-doc \
  --disable-programs --disable-network --disable-avdevice --disable-avfilter --enable-swresample --disable-everything \
  --disable-iconv --disable-schannel --disable-bzlib --disable-zlib --disable-lzma --disable-sdl2 \
  --enable-small --enable-avcodec --enable-avformat --enable-swscale --enable-w32threads --enable-mediafoundation \
  --enable-ffnvcodec --enable-nvenc --enable-libaom --enable-libdav1d --enable-libkvazaar --enable-libopenh264 \
  --enable-encoder=libaom_av1,libkvazaar,libopenh264,hevc_nvenc,av1_nvenc,hevc_mf,av1_mf,aac \
  --enable-decoder=h264,hevc,libdav1d,aac,mp3float --enable-parser=h264,hevc,av1,aac,mpegaudio --enable-demuxer=mov --enable-muxer=mp4 \
  --enable-protocol=file --extra-cflags="-MT -Gy -Gw -DKVZ_STATIC_LIB" --extra-ldflags="-OPT:REF"
fi
# Localized MSVC can omit generated includes from the dependency files.
# Always rebuild the registry when configure changes the available codecs.
make -j5 --eval='libavcodec/allcodecs.o: libavcodec/codec_list.c' all
make install-libs install-headers
