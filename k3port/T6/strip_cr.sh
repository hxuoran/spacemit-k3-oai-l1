#!/bin/bash
# 去掉 T6 文本文件的 CR。只动本目录。
exec </dev/null
sed -i 's/\r$//' /opt/oai/k3_port/T6/k3rt.h
sed -i 's/\r$//' /opt/oai/k3_port/T6/k3rt.c
sed -i 's/\r$//' /opt/oai/k3_port/T6/k3rt_rvv.c
sed -i 's/\r$//' /opt/oai/k3_port/T6/test_k3rt.c
sed -i 's/\r$//' /opt/oai/k3_port/T6/build_and_test.sh
sed -i 's/\r$//' /opt/oai/k3_port/T6/NOTES.md
echo STRIP_OK
