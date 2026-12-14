class NceiCpp < Formula
  desc "C++23 SDK for NOAA NCEI climate data APIs"
  homepage "https://github.com/Reddimus/ncei-cpp"
  url "https://github.com/Reddimus/ncei-cpp/archive/refs/tags/v0.5.0.tar.gz"
  # Replace sha256 with the v0.5.0 release tarball checksum upon tagging.
  sha256 "0000000000000000000000000000000000000000000000000000000000000000"
  license "MIT"
  head "https://github.com/Reddimus/ncei-cpp.git", branch: "main"

  depends_on "cmake" => :build
  depends_on "curl"

  resource "glaze" do
    url "https://github.com/stephenberry/glaze/archive/refs/tags/v9.1.0.tar.gz"
    sha256 "55f8a675397c505f9bee6c160e1c26b0085868f185d04d7a7727531fdbff4bd4"
  end

  def install
    glaze_dir = buildpath/"glaze"
    glaze_dir.install resource("glaze")

    args = %W[
      -DFETCHCONTENT_SOURCE_DIR_GLAZE=#{glaze_dir}
      -DNCEI_BUILD_TESTS=OFF
      -DNCEI_BUILD_EXAMPLES=OFF
      -DNCEI_BUILD_BENCHMARKS=OFF
      -DNCEI_BUILD_FUZZERS=OFF
      -DNCEI_ENABLE_LTO=OFF
    ]

    system "cmake", "-S", ".", "-B", "build", *args, *std_cmake_args
    system "cmake", "--build", "build"
    system "cmake", "--install", "build"
  end

  test do
    (testpath/"test.cpp").write <<~CPP
      #include <ncei/ncei.hpp>
      int main() {
        ncei::Dataset out;
        const ncei::Result<void> res = ncei::deserialize_dataset(R"({"id":"GHCND"})", out);
        return res && out.id == "GHCND" ? 0 : 1;
      }
    CPP
    system ENV.cxx, "-std=c++23", "test.cpp",
           "-I#{include}", "-L#{lib}",
           "-lncei_cdo", "-lncei_data", "-lncei_models", "-lncei_http", "-lncei_core",
           "-lcurl", "-o", "test"
    system "./test"
  end
end
