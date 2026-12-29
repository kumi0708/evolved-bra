# evolved-bra

**[Three.js の比較ビューアを開く](https://kumi0708.github.io/evolved-bra/)**

**原記事**　Yu-muimi（2026年12月29日）[「揺れの抑制と低い締め付けを両立するブラ設計の探索」](https://yu.muimiapps.com/writing/evolved-bra)

**原作**　[Yu-muimi/evolved-bra](https://github.com/Yu-muimi/evolved-bra)（MIT）　｜　[記事の表5〜7を再現する手順](docs/REPRODUCE.md)

[BカップとJカップの比較を開く](https://kumi0708.github.io/evolved-bra/?cup=J)

左右の選択欄で **AA〜Jカップ** を選べます。同じカップの中でもスライダーで微調整でき、従来の138段階を維持しています。マウスを重ねると片胸の体積の目安を表示します。

カップはこのモデルの立位のトップとアンダー（約84.5 cm）の差から見積もった目安です。[ワコールのサイズ表](https://www.wacoal.jp/advice/contents/post-15.html)にあるAA〜Iの中心値に最も近い記号を使い、Jは同じ2.5 cm間隔を延長しています。市販品の適合を保証するものではありません。

下の3点はGPUでの計算値です。310〜770 mL の中間90段階は前後の計算値から走行中の形状と数値を線形補間したもので、画面に「推定」と表示されます。

| 目安 | 計算モデル | ビューアでの扱い |
|---|---|---|
| AA（310 mL） | 小（s） | このフォークで走行を追加計算 |
| A（515 mL） | 中（m） | このフォークで走行を追加計算 |
| B（770 mL） | 大（l） | 原記事の表5〜7と同じ条件で6運動に対応、初期値 |

800〜3,000 mL は770 mLの動きに合わせて胸と布の形状を一緒に拡大するプレビューです。指定した体積は目安です。体積や動きの正確さは検証しておらず、この範囲では揺れ・負荷・圧力・きつさの数値を表示しません。

両側が 770 mL 以上なら、歩行、階段の上り・下り、走行、速い走行、ジャンプを選べます。片側でも 770 mL 未満に変えると走行に切り替わります。揺れと付け根の負荷は各サイズのブラなしを基準にし、減少をマイナスで表します。きつさの基準は全サイズ共通で、大のスポブラ Standard が約 1.0 です。肩の圧力は立位の値です。

「原記事と結果」では著者が公開した6運動の集計と記事へのリンクを確認できます。比較画面の770 mLの走行以外はこのフォークで再計算した値です。[照合差の詳細](docs/REPRODUCE.md#このフォークでの照合結果)も公開しています。立体表示の肌の質感、布の細かなシワ、肩ひもの補正は表示用です。物理計算と採点は原作のままです。

胸の揺れを有限要素法で計算し、揺れを抑えながら体を締め付けないブラの型を、進化計算と機械学習で探すプログラムと、その結果です。

*Finite-element simulation of breast motion on the GPU, with an evolutionary search for bra patterns that reduce motion without squeezing the body. Documentation is in Japanese. Start with `python export.py` to reproduce the results table, or `python evolve.py sports` to run your own search.*

## 結果

![5つの型の結果](docs/images/results.png)

6つの運動（歩く、階段の上り・下り、走る、速く走る、ジャンプ）の平均。揺れと負荷は、ブラなしと比べた減り方です。

| | スポブラ Standard | スポブラ Evolved | 普通のブラ Standard | 普通のブラ Evolved |
|---|---|---|---|---|
| 先端の揺れ | −58% | **−59%** | −33% | −33% |
| 付け根の負荷 | −39% | **−53%** | −29% | −30% |
| きつさ | 1.00 | **0.49** | 2.32 | **0.56** |
| 肩の圧力 | 2.7 kPa | **1.8 kPa** | 4.6 kPa | **2.7 kPa** |
| ワイヤー | なし | なし | 鋼 | **なし** |

- 揺れは同じくらいのまま、着心地が良くなりました。スポブラは、体を押す圧力から計算したきつさが約半分（1.00 → 0.49）です。普通のブラは、肩の圧力が約4割減りました。
- Standard は計算用の基準の型で、特定の商品ではありません。Evolved は探索で見つけた型です。
- **数値はすべて計算の結果で、人が着けて測った値ではありません。** 胸が大きめの1人分の体の値で、圧力は立った姿勢の値です。実測と合わない所、負けた所、仮定は [docs/RESULTS.md](docs/RESULTS.md) に書いてあります。

[運動ごとの比較（画像）](docs/images/by_motion.png)

## 必要なもの

- NVIDIA の GPU（作者は RTX 4070 SUPER で確かめました）
- Python 3.10
- 画面を見るためのブラウザ

GPU がなくても、同梱した「走る」の立体を見ることと、`test_evolve.py` はできます。

## 使い方

```
git clone https://github.com/kumi0708/evolved-bra.git
cd evolved-bra
python -m venv .venv
.venv\Scripts\activate          （Linux は source .venv/bin/activate）
pip install -r requirements.txt
```

確かめたのは Windows 11 だけです。Linux では試していません。

### 立体で見る

```
python serve.py
```

2つの型を並べて動かします。選べる運動は左右の型とサイズに共通するものです。データは `export.py` で追加できます。

### 結果の表を計算し直す

```
python export.py
```

4つの型を着せて6つの運動をさせ、表の数値を `results/six_moves.json` に、立体を `web/data/moves/` に書き出します。約20分かかりました（RTX 4070 SUPER）。

### 自分で探す

```
python evolve.py sports
python evolve.py regular
```

1案に約1分、380案で約6時間です。結果は1案ずつ `runs/` に書き足すので、途中で止めても同じ命令で続きから再開します。見つけた型は、次のように着せて見られます。

```
python export.py --log runs/sports.jsonl --name my_bra
```

`--id 40` を付けると、点の1位ではなく、その番号の型を着せます。

条件を変えたいときは、ここを直します。

| 変えたいこと | ファイル |
|---|---|
| きつさや硬い生地をどれだけ嫌うか | `score.py` の `WEIGHT` |
| 学習に使う体・運動・着け方 | `multi.py` の `FINAL` |
| 型の値の範囲 | `design_full.py`、`design_soft.py`（スポブラ）、`design_bra_full.py`、`design_bra.py`（普通のブラ） |
| 組織と動きの値 | `materials.py`、`model.py` の `MOVES` |

### 確かめる

```
python test_evolve.py           探索が、記録と同じ案を提案するか（GPU 不要）
python test_fem.py              有限要素法を、式で解ける問題と比べる
python test_back.py             背中の帯と、着け方の条件
python validate.py sports hold  学習に使っていない体と運動で測る
python compare_fabrics.py       見つけた型の、どこの生地が効いているか
python compare_markers.py       胸の表面19点の動きを、24人の実測と比べる
python band_slip.py             下の帯が、走るうちに上へずれるか
```

`validate.py` は細かい網目で3つの体を計算するので、30分ほどかかります。

GPU やドライバーが違うと、数値が少し変わるかもしれません。その差で学習の途中の選び方が変わるので、`evolve.py` をはじめから走らせても、同じ型に行き着くとは限りません。

## しくみ

1. 胸を脂肪・乳腺・皮膚・靱帯・筋肉に分け、有限要素法で動きを計算する
2. ブラを着せる。体には貼り付けず、押し合う力と摩擦だけで支える
3. 運動の動きを胴に与え、揺れ、付け根の負荷、体を押す圧力を測る
4. 点 ＝ 揺れと付け根の負荷の減り方 − 15 × きつさ − 30 × 硬い生地の量。重みは作者の決めごと
5. 点の良い型を混ぜて次の候補を 600 案作り、ガウス過程の予想で 12 案に絞って計算する

## ファイル

| ファイル | 中身 |
|---|---|
| `solver.py` | GPU の有限要素法 |
| `model.py`、`materials.py` | 体・動き・ブラの作り、材料の値と出どころ |
| `run.py`、`evaluate.py`、`multi.py` | 着せて動かす、測る、体と条件の組 |
| `design*.py` | 数の並びとブラの型の変換 |
| `score.py`、`evolve.py`、`pick.py` | 採点、探索、比べる型の選び方 |
| `export.py`、`serve.py`、`web/` | 数値と立体の書き出し、画面 |
| `param_list.py`、`body_shape.py` | 値の一覧を作る、まわりの体の形を作る（MakeHuman のデータが別に必要） |
| `logs/` | 学習の全記録（1行に1案：型の値、親、測った値） |

説明書：[結果と限界](docs/RESULTS.md)、[研究の経過](docs/HISTORY.md)、[値の一覧](docs/PARAMETERS.md)、[文献](docs/REFERENCES.md)、[AI エージェント向けの案内](AGENTS.md)

## アイデアのもと

[@ru__ru__ru__ru](https://x.com/ru__ru__ru__ru) さんが X に投稿した、胸部の有限要素解析を見て始めました（[1](https://x.com/ru__ru__ru__ru/status/2136375020251484313)、[2](https://x.com/ru__ru__ru__ru/status/2136341815746031794)、[3](https://x.com/ru__ru__ru__ru/status/2136337948304154794)、[4](https://x.com/ru__ru__ru__ru/status/2136339966364119100)）。組織の硬さなど、一部の値も投稿を参考にしています。プログラムは独自に書いたもので、ご本人はこのリポジトリに関わっていません。

## ライセンス

プログラムと結果は [MIT](LICENSE)。同梱しているほかの人の成果物は [THIRD_PARTY.md](THIRD_PARTY.md) にまとめました。
