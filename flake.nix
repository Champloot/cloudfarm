{
  description = "cloudfarm: an idle typing game in the terminal";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
    in {
      # nix develop (or direnv with `use flake`), then: make && ./cloudfarm
      devShells.${system}.default = pkgs.mkShell {
        packages = [ pkgs.ncurses pkgs.python3 pkgs.python3Packages.pyte ];
      };
    };
}
