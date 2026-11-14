#!/usr/bin/env python3
import os
import pathlib
import subprocess

os.chdir("/opt/oai/openairinterface5g/cmake_targets/ran_build/build")
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
print(
    "HMP",
    open("/proc/self/status")
    .read()
    .split("Cpus_allowed_list:")[1]
    .splitlines()[0]
    .strip(),
)
raise SystemExit(
    subprocess.call(
        [
            "taskset",
            "-c",
            "8-15",
            "./ldpctest",
            "-v",
            "_spacemit",
            "-n",
            "20",
            "-s",
            "0",
            "-S",
            "1",
            "-t",
            "0.2",
            "-l",
            "8448",
            "-r",
            "1",
            "-d",
            "3",
            "-i",
            "5",
        ]
    )
)
