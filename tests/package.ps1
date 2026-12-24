param([Parameter(Mandatory)][string]$Root,[switch]$Probe)
$ErrorActionPreference="Stop"
if (!(Test-Path -LiteralPath "$Root/portable_mode")) {throw "Portable marker missing"}
cmake --install build --prefix build/package --config Release
if($LASTEXITCODE) {throw 'install failed'}
Compress-Archive -Path build/package/simple-glitch -DestinationPath dist/simple-glitch-1.0.1-windows-x64.zip -Force
Expand-Archive -LiteralPath dist/simple-glitch-1.0.1-windows-x64.zip -DestinationPath "$Root/plugins" -Force
if ($Probe) {
 [void][IO.Directory]::CreateDirectory("$Root/plugins/sg-test/data")
 Copy-Item -LiteralPath build/Release/sg-test.dll -Destination "$Root/plugins/sg-test/sg-test.dll"
}
