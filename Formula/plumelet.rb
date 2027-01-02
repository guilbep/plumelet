# Written by Formula/formula.sh for each release
class Plumelet < Formula
  desc "Makes websites from Markdown and templates, in several languages"
  homepage "https://github.com/guilbep/plumelet"
  license "MIT"

  on_macos do
    depends_on arch: :arm64
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.6/plumelet-macos-arm64.tar.gz"
      sha256 "2b4a5dc07433fd6252429fbd875e1fb78eb0a5f63d40fe4e70bb4b8e268800b7"
    end
  end

  on_linux do
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.6/plumelet-linux-arm64.tar.gz"
      sha256 "c45c5b25fba6250ada8236b55a14097f07db392dd780751a27840dbf9fe3f9ae"
    end
    on_intel do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.6/plumelet-linux-x64.tar.gz"
      sha256 "bc2cb46913f68c8ce6cd7c48dbbe725e2017d4290d15667fb9d315dccd4d18d9"
    end
  end

  def install
    bin.install "plumelet"
    doc.install "LICENSES"
  end

  test do
    system bin/"plumelet", "new", "site"
    system bin/"plumelet", "site"
    assert_path_exists testpath/"site/dist/en/index.html"
  end
end
