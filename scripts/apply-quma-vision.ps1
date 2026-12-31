# -*- coding: utf-8 -*-
"""一键把 Quma v0.2.3 源码打上 Quma-Vision 补丁（不自动编译）。"""
param(
    [Parameter(Mandatory = $true)][string]$QumaSrc,
    [string]$PatchesDir = $PSScriptRoot
)
$ErrorActionPreference = 'Stop'

if (-not (Test-Path (Join-Path $QumaSrc 'engine\quma_engine_dll.cu'))) {
    throw "未找到 Quma v0.2.3 源码目录：$QumaSrc"
}
if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    throw '需要 git 才能应用补丁（git apply）；请先安装 Git。'
}

Push-Location $QumaSrc
try {
    Write-Host '[1/3] 应用 PR #7 gfx1103 性能补丁...'
    git apply --ignore-whitespace (Join-Path $PatchesDir 'patches\pr7-gfx1103-perf.patch')
    Write-Host '[2/3] 应用 Quma-Vision 视觉补丁...'
    git apply --ignore-whitespace (Join-Path $PatchesDir 'patches\quma-vision-upstream.patch')
    Write-Host '[3/3] 复制视觉桥源码...'
    New-Item -ItemType Directory -Force (Join-Path $QumaSrc 'patch_vision') | Out-Null
    Copy-Item (Join-Path $PatchesDir 'vision-bridge\quma_vision_bridge.cpp') `
        (Join-Path $QumaSrc 'patch_vision\quma_vision_bridge.cpp') -Force
    Write-Host '完成。请按 docs/BUILD.md 继续执行编译步骤。'
} finally {
    Pop-Location
}
