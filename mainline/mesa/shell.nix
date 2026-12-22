{ pkgs ? import <nixpkgs> { } }:
let llvm = pkgs.llvmPackages; in
pkgs.mkShellNoCC {
  packages = [ pkgs.meson pkgs.ninja pkgs.pkg-config pkgs.bison pkgs.flex pkgs.glslang pkgs.wayland-scanner pkgs.mesa.cross_tools
    llvm.clang-unwrapped llvm.lld llvm.llvm pkgs.stdenv.cc
    (pkgs.python3.withPackages (p: [ p.mako p.packaging p.pyyaml p.ply p.pycparser ])) ];
  CLANG = "${llvm.clang-unwrapped}/bin";
  RES = "${llvm.clang-unwrapped.lib}/lib/clang/${pkgs.lib.versions.major llvm.clang-unwrapped.version}";
}
