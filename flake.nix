{
  description = "potion: a typing game where words are ingredients";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
    in {
      # nix develop (or direnv with `use flake`), then: make && ./chain
      devShells.${system}.default = pkgs.mkShell {
        packages = [ pkgs.pkg-config ];
        buildInputs = [ pkgs.raylib ];
      };
    };
}
