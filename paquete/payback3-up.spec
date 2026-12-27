# payback3-up.spec — M8. Lo genera scripts/paquete.sh (pone @VER@ y @REL@) a partir de un árbol ya compilado: el paquete no
# compila nada al construirse y no lleva nada del juego; el juego se recompila en el equipo del usuario, desde su APK.
%global debug_package %{nil}
%bcond_with qt
# libbionic.so es AArch64 (una imagen de datos para el runtime): ni strip ni dependencias automáticas para lo de lib64/payback3-up.
%global __os_install_post %{nil}
%global __provides_exclude_from ^%{_libdir}/payback3-up/.*$
%global __requires_exclude_from ^%{_libdir}/payback3-up/.*$
# libpb3.so se genera en el equipo del usuario (~/.cache/payback3/lib/...); el lanzador la pasa con LD_LIBRARY_PATH.
%global __requires_exclude ^libpb3\\.so.*$

Name:           payback3-up
Version:        @VER@
Release:        @REL@%{?dist}
Summary:        Payback 3 UP (Unofficial Port): Payback 3 en Linux, recompilado en tu equipo a partir de tu propio APK
# Componentes de terceros (detalle en THIRD_PARTY.md y en /usr/share/licenses/payback3-up): bionic (BSD-2-Clause, BSD-3-Clause, ISC, MIT,
# SunPro, y dtoa en gdtoa), arm-optimized-routines (MIT), llvm-libc y compiler-rt (Apache-2.0 WITH LLVM-exception), basis_universal y
# astc-encoder (Apache-2.0), Mesa y block_compression (MIT), dr_libs (MIT-0), MurmurHash3 (dominio público).
License:        MIT AND BSD-2-Clause AND BSD-3-Clause AND ISC AND SunPro AND dtoa AND Apache-2.0 AND Apache-2.0 WITH LLVM-exception AND MIT-0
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

%description
Lanzador, recompilador y runtime de Payback 3 UP, el port no oficial de Payback 3 para Linux x86-64. Recibe los APK de la copia del usuario,
comprueba la versión, recompila el código con clang, prepara las texturas y abre el juego. El paquete no contiene ningún fichero del juego.

%if %{with qt}
%package qt
Summary:        Lanzador gráfico de Payback 3 UP
License:        MIT
Requires:       %{name}%{?_isa} = %{version}-%{release}
Requires:       qt6-qtbase-gui >= 6.4
Recommends:     qt6-qttranslations

%description qt
Ventana para comprobar los requisitos, importar los APK, preparar el juego y abrirlo.

%endif

%prep
%setup -q

%build

%install
cp -a usr %{buildroot}/

%files
%{_bindir}/payback3-up
%dir %{_libexecdir}/payback3-up
%{_libexecdir}/payback3-up/pb3_m4
%{_libexecdir}/payback3-up/pb3_cache
%{_libexecdir}/payback3-up/pb3_config
%{_libexecdir}/payback3-up/recomp
%{_libdir}/payback3-up/
%{_datadir}/payback3-up/
%doc %{_docdir}/payback3-up/
%license %{_datadir}/licenses/payback3-up/

%if %{with qt}
%files qt
%{_libexecdir}/payback3-up/pb3_lanzador
%{_datadir}/applications/payback3-up.desktop
%{_datadir}/icons/hicolor/scalable/apps/payback3-up.svg
%endif
