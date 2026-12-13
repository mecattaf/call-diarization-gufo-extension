{
  description = "call_diarization: speaker-attributed transcription with NVIDIA Nemotron 3.5 Transcribe, as a Gufo extension";
  # Gufo with the timed speaker-attributed ASR results of gufo-org/gufo#1869
  # after its review (extension API 0.3.96 at this head). Re-pinned to the
  # merged gufo-org/gufo revision before 0.1.1 is tagged (docs/RELEASING.md).
  inputs.gufo.url = "github:mecattaf/gufo/a7e85e603667b155819ff6c391d9f351961111e3";
  inputs.nixpkgs.follows = "gufo/nixpkgs";
  nixConfig = {
    extra-substituters = [ "https://gufo.cachix.org" ];
    extra-trusted-public-keys = [
      "gufo.cachix.org-1:rfZe3n4lHINgyoACKzs5EthIZmBNvEyCCtufUpth0PE="
    ];
  };
  outputs =
    {
      self,
      gufo,
      nixpkgs,
    }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      version = (builtins.fromJSON (builtins.readFile ./extension.json)).version;
      # The commit this flake was evaluated from; `-dirty` for a modified tree.
      revision = self.rev or self.dirtyRev or "unknown";
      # NeMo-Speech.cpp 0.3.1 with patches/nvidia_sdk_details.patch (C ABI 3).
      nemo-speech-cpp = pkgs.callPackage ./nix/nemo-speech-cpp.nix { };
      host = gufo.packages.${system}.default;
      # Gufo's own module store: `gufo extension install` against the host's
      # SDK, as gufo.lib.withExtensionModules builds it. The host SDK does not
      # record the NeMo SDK, so find_package(NeMoSpeech) gets its prefix here.
      # The source is this flake's store path; Gufo records that path and the
      # source digest, and the package name below carries `revision`.
      modules =
        ((pkgs.callPackage "${gufo}/.devops/nix/extension-modules.nix" { }).store {
          gufo = host;
          extensions = [ self ];
        }).overrideAttrs
          { CMAKE_PREFIX_PATH = "${nemo-speech-cpp}"; };
    in
    {
      packages.${system} = {
        inherit nemo-speech-cpp modules;
        # The pinned Gufo loading this extension as a module.
        default =
          pkgs.runCommand "gufo-call-diarization-${version}-${builtins.substring 0 12 revision}"
            {
              nativeBuildInputs = [ pkgs.makeWrapper ];
              passthru = { inherit host modules nemo-speech-cpp revision; };
              meta.mainProgram = "gufo";
            }
            ''
              mkdir -p $out/bin
              makeWrapper ${host}/bin/gufo $out/bin/gufo \
                --set-default GUFO_EXTENSIONS_DIR ${modules}
              ln -s gufo $out/bin/gufo-server
            '';
      };
      formatter.${system} = pkgs.nixfmt-tree;
    };
}
