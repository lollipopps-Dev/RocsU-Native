#!/bin/bash
# at_once.sh <rocsu-cli command...>: for tests. The same command, but a program that runs gets all three cores at the same time, and not another order of turns.
command=(); files=0
for a in "$@"; do
  case $a in shuffle=*) continue ;; slow) files=2 ;; play) files=3 ;; esac
  command+=("$a")
  [ $files = 0 ] || [ $((--files)) != 0 ] || command+=(at-once)  # after the program and its build
done
exec "${command[@]}"
