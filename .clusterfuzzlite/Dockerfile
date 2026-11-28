# ClusterFuzzLite build image (same base as OSS-Fuzz); see docs/FUZZING.md
FROM gcr.io/oss-fuzz-base/base-builder:v1
RUN apt-get update && apt-get install -y make zip
COPY . $SRC/lzrans
WORKDIR $SRC/lzrans
COPY .clusterfuzzlite/build.sh $SRC/
