#!/bin/zsh
set -eu
cd "${0:A:h}"
xcrun clang++ -arch arm64 -O2 -std=c++20 -fobjc-arc -mmacosx-version-min=14.0 -Wall -DYL_WINTER=1 -DYL_ACCESS=1 -framework Metal -framework Foundation -framework Cocoa -framework QuartzCore -framework CoreGraphics -framework ImageIO -framework UniformTypeIdentifiers engine/src/Park.mm -o 验证/YonglianFull130
if [[ "${1:-}" = "app" ]]; then
python3 - <<'PY'
from pathlib import Path
import tempfile,plistlib,subprocess as sp,shutil
name='永联农耕园·全功能版 1.26.4'
dest=Path('交付')/(name+'.app')
with tempfile.TemporaryDirectory(dir='验证') as d:
 app=Path(d)/dest.name
 c=app/'Contents'
 (c/'MacOS').mkdir(parents=True)
 shutil.copy2('验证/YonglianFull130',c/'MacOS/YonglianFull')
 (c/'Info.plist').write_bytes(plistlib.dumps(dict(CFBundleExecutable='YonglianFull',CFBundleIdentifier='local.yonglian.complete1217.b130',CFBundleShortVersionString='1.26.4',CFBundleVersion='130',CFBundleName=name,CFBundleDisplayName=name,NSHighResolutionCapable=True,NSPrincipalClass='NSApplication',CFBundlePackageType='APPL',LSMinimumSystemVersion='14.0',CFBundleDevelopmentRegion='zh-Hans')))
 (c/'Resources').mkdir()
 for x in [Path('资源')/n for n in ['runtime','guide','PolyHaven.json','街区']]+[Path('engine/metal')]:
  sp.run(['/bin/cp','-cR',x,c/'Resources'/x.name],check=True)
 sp.run(['codesign','--force','--sign','-',app],check=True)
 sp.run(['codesign','--verify','--deep','--strict','--verbose=2',app],check=True)
 old=Path('验证')/('previous-'+Path(d).name+'.app')
 if dest.exists():dest.rename(old)
 try:app.rename(dest)
 except:
  if old.exists():old.rename(dest)
  raise
PY
fi
