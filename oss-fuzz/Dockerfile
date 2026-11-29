FROM gcr.io/oss-fuzz-base/base-builder
RUN apt-get update && apt-get install -y make zip
RUN git clone --depth 1 https://github.com/qbit-core/lzrans lzrans
WORKDIR lzrans
COPY build.sh $SRC/
