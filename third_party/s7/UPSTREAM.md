# Upstream s7 Provenance

- **Upstream Project:** s7 Scheme (Bill Schottstaedt, Stanford CCRMA)
- **Canonical URLs:**
  - `https://ccrma.stanford.edu/software/snd/snd/s7.c`
  - `https://ccrma.stanford.edu/software/snd/snd/s7.h`
  - Extracted from official CCRMA tarball `https://ccrma.stanford.edu/software/s7/s7.tar.gz` (direct GET on `/software/snd/snd/s7.c` returned HTTP 403 to `curl`, while `HEAD` reported identical `Content-Length: 4238169` and `cm-gitlab.stanford.edu/bil/s7` reported identical length)
- **Fetched (UTC):** `2026-12-11T00:44:28Z`
- **Version Banner (`s7.h`):** `S7_VERSION "11.9"` / `S7_DATE "10-Dec-2026"`
- **SHA-256 Checksums:**
  - `s7.c`: `b2f43656ad7dcd94d2c472fe6c1c14b99927639b16115e766b17f4fbe418e00a`
  - `s7.h`: `bc74a5b2f2bfe88f8f3f59112434632d53a11364c61423e347443ce4a2d08dac`
- **License:** `0BSD` (see `third_party/s7/LICENSE` and header in `s7.c`)
- **Compile Flags:**
  - `s7.c` is compiled in its own translation unit without `-Werror`:
    - macOS (`arm64`): `clang -std=c11 -O2 -DWITH_C_LOADER=0 -DWITH_SYSTEM_EXTRAS=0 -c third_party/s7/s7.c`
    - Windows cross-compile (`x86_64-windows-gnu`): `zig cc -target x86_64-windows-gnu -std=c11 -O2 -DWITH_C_LOADER=0 -DWITH_SYSTEM_EXTRAS=0 -DHAVE_COMPLEX_NUMBERS=0 -c third_party/s7/s7.c`
