{
  description = "Xpeccy+ ZX Spectrum emulator";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs =
    { self, nixpkgs, ... }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];

      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      packages = forAllSystems (pkgs: {
        default = pkgs.stdenv.mkDerivation {
          pname = "xpeccy-plus";
          version = builtins.replaceStrings [ "\n" "\r" ] [ "" "" ] (builtins.readFile ./VERSION);

          # Build the revision represented by this flake instead of fetching a
          # separate checkout from GitHub.
          src = self;

          nativeBuildInputs = [
            pkgs.cmake
            pkgs.pkg-config
            pkgs.qt6.wrapQtAppsHook
          ];

          buildInputs = [
            pkgs.qt6.qtbase
            pkgs.qt6.qt5compat
            pkgs.libGL
            pkgs.SDL2
            pkgs.zlib
            pkgs.curl
          ];

          # the version's date: the commit's, not the 1980 stdenv sets for every build
          env = nixpkgs.lib.optionalAttrs (self ? lastModified) {
            SOURCE_DATE_EPOCH = toString self.lastModified;
          };

          cmakeFlags = [
            "-DQTVERSION=6"
            # linked, not loaded at run time: the store has no global libcurl.so.4
            "-DCURL_DLOPEN=OFF"
          ];

          installPhase = ''
            runHook preInstall
            cmake --install . --prefix "$out"
            runHook postInstall
          '';

          meta = {
            description = "ZX Spectrum emulator";
            homepage = "https://github.com/dotkoval/xpeccy-plus";
            license = pkgs.lib.licenses.mit;
            mainProgram = "xpeccy-plus";
          };
        };
      });
    };
}
