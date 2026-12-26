#!/bin/sh
# Downloads the PhysX 2.8 headers (public repository, pinned commit) and applies two small compile fixes.
set -e
REV=2700894a877b6b34bef8c69177a4904d90f318b6
rm -rf physx _dl
git clone -q --filter=blob:none --no-checkout https://github.com/FWGS/XashXT.git _dl
git -C _dl checkout -q $REV -- phys_shared
mv _dl/phys_shared physx
rm -rf _dl
python3 - <<'PY'
import re
p='physx/Nxf.h'; s=open(p,encoding='latin1',newline='').read()
open(p,'w',encoding='latin1',newline='').write(s.replace('#include "vector.h"',''))
p='physx/win/NxMath_WIN.h'; s=open(p,encoding='latin1',newline='').read()
s=re.sub(r'NX_INLINE bool NxMath::isFinite\(NxF(32|64) f\)\s*\{[^}]*\}','',s)
open(p,'w',encoding='latin1',newline='').write(s)
PY
echo "PhysX headers ready in ./physx"
