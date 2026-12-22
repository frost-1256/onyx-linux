# Build environment for U-Boot (onyx): nix-shell uboot/shell.nix
{ pkgs ? import <nixpkgs> { } }:
let cross = pkgs.pkgsCross.aarch64-multiplatform;
in pkgs.mkShell {
  nativeBuildInputs = with pkgs; [
    gnumake bison flex dtc bc python3 pkg-config openssl gnutls
    cross.buildPackages.gcc
  ];
  buildInputs = with pkgs; [ openssl gnutls ];
  CROSS_COMPILE = "aarch64-unknown-linux-gnu-";
}
