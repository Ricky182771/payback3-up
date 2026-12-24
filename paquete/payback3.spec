# payback3.spec — M8. Lo genera scripts/paquete.sh (pone @VER@ y @REL@) a partir de un árbol ya compilado: el paquete no
# compila nada al construirse y no lleva nada del juego; el juego se recompila en el equipo del usuario, desde su APK.
%global debug_package %{nil}
# libbionic.so es AArch64 (una imagen de datos para el runtime): ni strip ni dependencias automáticas para lo de lib64/payback3.
%global __os_install_post %{nil}
%global __provides_exclude_from ^%{_libdir}/payback3/.*$
%global __requires_exclude_from ^%{_libdir}/payback3/.*$
# libpb3.so se genera en el equipo del usuario (~/.cache/payback3/lib/...); el lanzador la pasa con LD_LIBRARY_PATH.
%global __requires_exclude ^libpb3\\.so.*$

Name:           payback3
Version:        @VER@
Release:        @REL@%{?dist}
Summary:        Payback 3 UP (Unofficial Port): Payback 3 en Linux, recompilado en tu equipo a partir de tu propio APK
# Componentes de terceros (detalle en THIRD_PARTY.md y en /usr/share/licenses/payback3): bionic (BSD-2-Clause, BSD-3-Clause, ISC, MIT,
# SunPro), arm-optimized-routines (MIT), llvm-libc y compiler-rt (Apache-2.0 WITH LLVM-exception), basis_universal y
# astc-encoder (Apache-2.0), Mesa y block_compression (MIT), dr_libs (MIT-0), MurmurHash3 (dominio público).
License:        MIT AND BSD-2-Clause AND BSD-3-Clause AND ISC AND MIT AND Apache-2.0 AND Apache-2.0 WITH LLVM-exception AND MIT-0
Source0:        %{name}-%{version}.tar.gz
ExclusiveArch:  x86_64

# Recompilar el juego en el equipo: clang y lld, con las cabeceras de C++.
Requires:       clang
Requires:       lld
Requires:       libstdc++-devel
Requires:       glibc-devel
# Ventana, entrada, sonido y Vulkan.
Requires:       SDL3
Requires:       vulkan-loader
Requires:       vulkan-tools
Requires:       mesa-vulkan-drivers
# El lanzador.
Requires:       python3
Requires:       zenity
Requires:       gtk4 >= 4.10
Requires:       python3-gobject

%description
Lanzador, recompilador y runtime de Payback 3 UP, el port no oficial de Payback 3 para Linux x86-64. La primera vez pide el APK del juego (el del usuario,
de Play Store), comprueba que es la versión admitida, recompila su código en el equipo con clang y prepara las texturas; después
abre el juego. El paquete no contiene ningún fichero del juego.

%prep
%setup -q

%build

%install
cp -a usr %{buildroot}/

%files
%{_bindir}/payback3
%{_libexecdir}/payback3/
%{_libdir}/payback3/
%{_datadir}/payback3/
%{_datadir}/applications/payback3.desktop
%{_datadir}/icons/hicolor/scalable/apps/payback3.svg
%doc %{_docdir}/payback3/
%license %{_datadir}/licenses/payback3/
