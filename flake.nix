{
  description = "chain: a typing game like a marble shooter, with words (C + raylib)";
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
