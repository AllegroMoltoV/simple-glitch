# シンプルグリッチ / Simple Glitch

[![a11v lab](https://a11v.dev/badge.svg)](https://a11v.dev/simple-glitch)

OBS Studio のドックで映像と音声の[演出](docs/terms.md#ドックと操作)を設定し、グリッチを自動で発生させます。映像だけ、音声だけでも使えます。

![シンプルグリッチで映像にグリッチが発生する様子](.soko-kun/image.gif)

[アバターの映像と声が同時に乱れる様子を YouTube で見る](https://youtu.be/nKv12yUaAhQ)

[配信プラグイン倉庫くん](https://soko-kun.a11v.dev/plugins/allegromoltov/simple-glitch) / [Plugin Soko-kun](https://soko-kun.a11v.dev/plugins/allegromoltov/simple-glitch?lang=en)

## 初めて使うとき

1. OBS の「ドック」メニューで「シンプルグリッチ」を開きます。
2. 「演出を追加」を押し、映像または音声のソースを選びます。映像と音声を両方選ぶと、同じタイミングで効果が始まります。
3. 「発生頻度」を「多い」に近づけると、グリッチが増えます。「少ない」の端でもグリッチが発生します。「発生間隔」を「ランダム」から「等間隔」に近づけると、発生のタイミングがそろいます。
4. 演出名の左のチェックを外して、元の出力に戻します。ドックを閉じても処理は続きます。

## 使う効果を変える

「設定」で演出名と[効果](docs/terms.md#効果)を変更し、「保存」を押します。最初は映像 7 種類と音声 4 種類が抽選の対象です。使いたい効果だけにチェックを付けます。片方の効果をすべて外すと、その出力を加工しません。

「映像」にソースやグループを選ぶと、OBS がその対象を本番映像に出力している間だけ音声に効果がかかります。映像に関係なく音声だけを加工するには、「映像」で「なし」を選びます。

たとえば、同じアバターとマイクを複数のシーンで使っていても、特定のシーンだけで映像と声を乱せます。そのシーンでアバターを専用のグループに入れ、「映像」にそのグループを、「音声」にマイクを選びます。アバターを直接選ぶと、そのアバターを使うすべてのシーンで演出を共有します。

別の演出で使用中の映像や音声は重複して選べません。対象を削除した後は、同じ名前で作り直しても再選択が必要です。音声を聞く際に OBS のモニタリング設定を変更する場合は、音の回り込みに注意してください。プラグインがモニタリング設定を変更することはありません。

## インストール

[Releases](https://github.com/AllegroMoltoV/simple-glitch/releases/latest) で OS に合うファイルを選びます。ダウンロード後に SHA-256 を計算し、リリースノートの同じファイル名の値と照合してください。インストール前に OBS を終了します。

### Windows x64

ZIP を展開し、simple-glitch フォルダーを `C:\ProgramData\obs-studio\plugins` に置きます。ポータブル版では OBS の展開先の plugins フォルダーを使います。OBS Studio 33.0.3 で動作を検証し、33.1.0 で読み込みを確認しました。

### Ubuntu 26.04 x86_64

OBS Studio 33.0.3 の公式 deb 版で検証しました。公式 PPA の `ppa:obsproject/obs-studio`から apt で導入する場合も、OBS Studio 33.0.3 以降が必要です。ダウンロードした deb のあるディレクトリで `sudo apt install ./simple-glitch-1.1.0-x86_64-linux-gnu.deb` を実行します。Flatpak 版の OBS は対象外です。

## データの扱い

映像と音声を OBS 内で処理します。プラグインから外部へ通信しません。

## ライセンス

[GPL-2.0-or-later](LICENSE)。ビルド設定は [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate) を基にしています。音声処理の参考は [Simple Glitch](https://github.com/AllegroMoltoV/simple-glitch-audio) です。ドックの SVG と映像効果はこのプラグイン用に作成しました。ドックのアイコンとシェーダーにも GPL-2.0-or-later を適用します。掲載用ロゴにはドックのアイコンを PNG に変換して使っています。音声版の[MITライセンス](data/LICENSE-MIT.txt)も同梱します。OBS と Qt を同梱しません。有料機能、有料サービスへの依存、商用利用を制限する同梱素材はありません。

<img src="https://raw.githubusercontent.com/AllegroMoltoV/a11v-dev/main/site/assets/logo-on-light.svg#gh-light-mode-only" alt="a11v lab" width="120"><img src="https://raw.githubusercontent.com/AllegroMoltoV/a11v-dev/main/site/assets/logo-on-dark.svg#gh-dark-mode-only" alt="a11v lab" width="120">

by [a11v lab](https://a11v.dev/simple-glitch).

a11v lab のロゴは、このリポジトリのライセンスの対象外です。 / The a11v lab logo is not covered by this repository's license.
