{
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { nixpkgs, ... }:
    let
      forAllSystems = nixpkgs.lib.genAttrs [ "aarch64-darwin" "x86_64-linux" ];
    in
    {
      devShells = forAllSystems (system:
        let pkgs = nixpkgs.legacyPackages.${system};
        in {
          default = pkgs.mkShell {
            packages = with pkgs; [ gcc-arm-embedded-13 openocd gnumake jdk21_headless (python3.withPackages (p: [ p.pyserial ])) unzip ];
            shellHook = ''
              export GSDK="$PWD/.deps/gecko_sdk"
              export ARM_GCC_DIR="${pkgs.gcc-arm-embedded-13}"
              export PATH="$PWD/.deps/slc_cli:$PATH"
            '';
          };
        });
    };
}
