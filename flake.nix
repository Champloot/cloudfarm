{
  description = "cloudfarm: a typing game about a mountain that makes clouds (C + raylib)";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
    in {
      # nix develop (or direnv with `use flake`), then: make && ./cloudfarm
      devShells.${system}.default = pkgs.mkShell {
        packages = [ pkgs.pkg-config ];
        buildInputs = [ pkgs.raylib ];
      };
    };
}
