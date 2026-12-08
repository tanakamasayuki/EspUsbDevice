# Footprint 計測スケッチ

> English: [README.md](README.md)

`tools/footprint_matrix.py` が使う、固定の計測用 sketch です。利用者向けの example
ではありません。小さく、変えずに保ってください。sketch を変えると、すべての
ライブラリの版の計測の基準が変わります。

`Base` は、Function のない device を開始するだけの大きさを測ります。ほかの sketch は
Function を 1 つ登録し、Flash と static RAM の増分を `Base` と比べられるようにします。
使われないライブラリのコードは linker が除くので、各 sketch は Function を作り、
device を開始する必要があります。v3 のすべてのリリースで build できるように、
v3.0.0 からある API だけを使います。
