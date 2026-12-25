#!/usr/bin/env python3
"""Build stress harness against the production engine, with separate sanitizers."""
import argparse
from pathlib import Path
import os
import subprocess

ROOT=Path(__file__).resolve().parents[1]

def main():
    p=argparse.ArgumentParser()
    p.add_argument('--sanitizer',choices=('address','thread','none'),required=True)
    p.add_argument('--mode',choices=('rebuild','reuse','race'),required=True)
    p.add_argument('--iterations',type=int,required=True)
    a=p.parse_args()
    build=ROOT/'build'
    build.mkdir(exist_ok=True)
    exe=build/f'stress-{a.sanitizer}'
    flags=['-O1','-g','-fno-omit-frame-pointer','-fno-pie','-no-pie']
    env=os.environ.copy()
    if a.sanitizer=='address':
        flags+=['-fsanitize=address,undefined','-fno-sanitize-recover=all','-DSCANNER_STRESS_ASAN']
        env['ASAN_OPTIONS']='detect_leaks=1:halt_on_error=1:quarantine_size_mb=32'
        env['UBSAN_OPTIONS']='halt_on_error=1:print_stacktrace=1'
        env['LSAN_OPTIONS']='exitcode=23'
    elif a.sanitizer=='thread':
        flags+=['-fsanitize=thread','-fno-sanitize-recover=all']
        env['TSAN_OPTIONS']='halt_on_error=1:exitcode=66'
    sources=[str(path) for path in sorted((ROOT/'src').rglob('*.cpp')) if path != ROOT/'src/cli/main.cpp']
    subprocess.run([os.environ.get('CXX','g++'),'-std=c++20','-pthread','-I'+str(ROOT/'src'),*flags,
                    str(ROOT/'tests/stress.cpp'),*sources,'-lcrypto','-o',str(exe)],check=True)
    subprocess.run([str(exe),a.mode,str(a.iterations)],env=env,check=True)

if __name__=='__main__':
    main()
