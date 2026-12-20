# Builds MangaDS.3dsx and MangaDS.cia with the devkitPro toolchain in Docker.
$root = Split-Path $PSScriptRoot
docker build -q -t mangads-build $PSScriptRoot
if ($LASTEXITCODE) { exit 1 }
docker run --rm -v "${root}:/work" -w /work mangads-build bash -c "make -j4 && bash tools/make_cia.sh"
exit $LASTEXITCODE
