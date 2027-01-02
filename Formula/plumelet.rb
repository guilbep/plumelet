# Written by Formula/formula.sh for each release
class Plumelet < Formula
  desc "Makes websites from Markdown and templates, in several languages"
  homepage "https://github.com/guilbep/plumelet"
  license "MIT"

  on_macos do
    depends_on arch: :arm64
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.8/plumelet-macos-arm64.tar.gz"
      sha256 "c584f7465fb3ee8c2edc47a459317e245033ed0701a1797d45f82b1f8c4696a9"
    end
  end

  on_linux do
    on_arm do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.8/plumelet-linux-arm64.tar.gz"
      sha256 "96716c9a8814c9788e6b4eb8ea887c1c6922d309987e0316b877ddbdd2d352b0"
    end
    on_intel do
      url "https://github.com/guilbep/plumelet/releases/download/v0.1.8/plumelet-linux-x64.tar.gz"
      sha256 "532cc4fe782a608a42c97068213c471b70704853fbd2ad040c648e870a4e368f"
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
