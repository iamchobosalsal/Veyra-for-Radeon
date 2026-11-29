# Microsoft D3DCompiler redistributable

The Radeon 1.0.1 binary package includes the unmodified x64
`D3Dcompiler_47.dll` from the Windows SDK `Redist/D3D/x64` directory.

- Copyright: Microsoft Corporation.
- File version: 10.0.26100.9457.
- SHA256: `1da540a0ddbc54de4142570c8ec4a4566ef610fce72c181efb55a9332c480790`.
- License: Microsoft Windows SDK distributable-code terms. This component is
  not relicensed under the application's GPL or the NR runtime's MIT license.
- Placement: beside the versioned player; never install it into a Windows
  system directory as part of this package.

Microsoft documents application-local redistribution of the Windows SDK's
D3DCompiler DLL in [Where is the DirectX SDK?](https://learn.microsoft.com/en-us/windows/win32/directx-sdk--august-2009-)
and [Framework Packages](https://learn.microsoft.com/en-us/gaming/gdk/docs/features/common/packaging/packaging-framework-packages).
The original Microsoft signature and binary bytes are preserved.

This version is required for the NR codec's Shader Model 5.1 compilation. A
Windows 8.1 compiler can load successfully but reject `cs_5_1`; release staging
therefore performs a cold compilation check in addition to a file-hash check.
