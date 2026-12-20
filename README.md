# ProjectClub

プロジェクターをクラブのレーザー代わりにする、音連動ライトショーアプリ。
PCで流れている音を拾い、ビート・ドロップ・音量・ジャンルに合わせて
レーザーと画面フラッシュで場を盛り上げます。

## Windows版（本命）

`ProjectorLaser.exe` をダブルクリックするだけです。
WASAPIループバックでPCの再生音を自動で拾い（共有ダイアログなし）、
プロジェクター側の画面にボーダーレス全画面表示されます。
操作GUIは手元のモニターに常駐します。

- プロジェクターはHDMI接続し、Windowsの表示設定を「表示画面を拡張する」にしてください。
- 無音になると真っ暗になり、音が戻るとすぐ復帰します。
- ドロップ検知・パターン切替・色は自動です。手動操作は不要です。
- 未署名exeのため、初回起動時にSmartScreen警告が出る場合があります。
  その場合は「詳細情報」→「実行」を選んでください。

exeはこのリポジトリ直下の `ProjectorLaser.exe` と、
[Releases](../../releases) からダウンロードできます。
GitHub Actionsでの自動ビルドは未設置です
（任意手順の雛形は `docs/build-workflow.yml.txt`）。

## ウェブ版

`web/index.html` をブラウザで開くだけで動きます（three.js / Meyda同梱、外部依存なし）。
公開版: https://projectclub.max7.work

- 入力: デモ信号 / マイク / 画面共有のシステム音声 / 音楽ファイル
- 画面音声はChrome/Edge推奨。共有ダイアログで「音声を共有」に
  チェックを入れてください。
- 詳細は [web/README.md](web/README.md) を参照。

## モード

LASER / 縦バー / LASER+バー / FLASH / WAVE RIBBON / TERRAIN /
WIREFRAME WAVE / ORB の全8種。`V`キー・GUI・右クリックで切替。

- LASER: 48本のビーム、全65パターン。放射収束はビルドアップ専用。
  ビーム根元のグローはなし（安っぽくなるため）。
- 縦バー: 緑→ライム→黄→橙→赤、彩度100の滑らかなグラデーション。
- ORB: NCS風の円形ビジュアライザー。正円、右寄り、音量で膨張、
  ドット格子の膜、1曲1色。研究メモは `docs/` を参照。

## 主なキー（Windows版）

| キー | 動作 |
|---|---|
| V / Tab | モード切替 |
| C | 色パレット切替 |
| L | CLUBプリセット（眩しさ・激しさ最大寄り） |
| Space | ドロップ手動発火（補助。自動検知が本命） |
| G / Ctrl+Shift+G | 操作GUI再表示 |
| B | ブラックアウト |
| E | ENDSHOW |
| M | デモ信号 |
| P / A | ディスプレイ切替 / 全画面ミラー |

GUIを閉じても終了しません。再表示は上記キーのほか、演出画面の
右クリック・ダブルクリック・タスクトレイアイコンでもできます。

## 仕組みと研究

- FFT4096、64対数バンド＋6帯域、セクション推定
  （INTRO / GROOVE / BREAK / BUILD / DROP / ANTICLIMAX）
- ジャンル推定19分類＋ZAAG属性。120ジャンル・3,000曲超を
  実音声解析して特徴を学習（音声は解析後に削除済み）
- NCSのMusic Video 300本超をフレーム計測してORBを再現
- 研究の全文は [docs/RESEARCH.md](docs/RESEARCH.md)

## ソース

- `src/main.cpp` — Windowsネイティブ版（C++17 / Win32 / Direct3D 11 / HLSL / WASAPI）
- `src/build.bat` / `src/build.sh` — ビルドスクリプト
- `src/simulate.py` — 検知・パターン・無音ゲートのシミュレーション検証
- `web/` — ウェブ版（three.js / WebGL2 + Meyda、`web/app.js` に全バンドル済み）

## 注意

- 強いフラッシュを含みます。光感受性のある方はご注意ください。
- 実機（プロジェクター）での見え方は環境により異なります。

## ウェブ版デプロイ（Cloudflare Pages）

- ビルドコマンド: なし（`web/app.js` は three.js / Meyda 同梱の全バンドル済み）
- 出力ディレクトリ: `web`
- ルートディレクトリ: リポジトリ直下
- CDN読み込みは使わない。`web/index.html` と `web/app.js` だけで動く
