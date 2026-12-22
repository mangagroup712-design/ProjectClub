# ProjectClub Web (WebGL2 edition)

ブラウザ版。three.js + UnrealBloomPass + Meyda を esbuild でローカルバンドル済み（CDN依存なし、オフライン可）。

## 開き方
`index.html` と `app.js` を同じフォルダに置いて開く。GitHub Pages でもそのまま動く。
マイク／画面音声は HTTPS または localhost が必要（ブラウザ仕様）。

## モード
LASER（71パターン、幾何学6型 GEO POLYGON/STAR/CONCENTRIC/HONEYCOMB/TORUS KNOT/LISSAJOUS 含む）/ BARS / LASER+BARS / FLASH / WAVE RIBBON / TERRAIN / WIREFRAME WAVE / ORB
入力: デモ（内蔵シンセ150BPM）/ マイク / 画面の音声 / 音楽ファイル
FFT4096、ビート・ドロップ自動検出、無音暗転、ジャンル推定（簡易移植）。

## 描画・演出
- HDRパイプライン: HalfFloatレンダーターゲット＋加算合成＋UnrealBloom（閾値0.50）＋ACESトーンマッピング（OutputPass）。ビーム交差部は加算でHDR値が積み上がり、白熱＋ブルームが最も強く出る（交差強調ブースト付き）。
- ビーム先端テーパー（根元幅の28%まで細る）、ヘイズ層（fbmノイズ場が時間でゆっくり流れる煙、LASER系モードのみ）。
- TAA: 履歴ブレンド（現フレーム重み0.25、3x3近傍クランプ。ジッターは再投影なしでは実測でちらつきが増えたため不採用）で細線ちらつき抑制。FPSが落ちると描画解像度スケールを1.0→0.6まで自動調整（ステータスに表示）。
- 帯域別オンセット分離: 低域（35-180Hz）キック→ビームの punch／ビート追跡、中域（1.2-5kHz）スネア・リード→アクセント、高域（6-16kHz）ハイハット→フラッシュ。各帯域スペクトルフラックス＋適応閾値＋不応期。
- パターン選択は直近12件を指数減衰で避ける重み付き抽選（同ファミリーも回避、DROPは32-70番を優遇）。
- BUILDでは密度（点灯率最大+47%）と動き速度（最大+85%）が上がり、ドロップ直前の一拍は暗転（1拍ブラックアウト→ダウンビートで解放＋白フラッシュ）。

URLパラメータ（検証用）: `?mode=0-7&pattern=0-70&pal=0-5&scale=0.4-1&shot=1&demo=1&notaa=1&nobloom=1`

## キー
V/Tab モード、C パレット、Space ドロップ、N パターン、T バー色、F 全画面、G GUI、B 暗転、L CLUB、+/- 感度

## 開発
```
npm install
npm run build   # src/main.js -> app.js
```
ライセンス: three.js MIT / Meyda MIT（LICENSE-*.txt 同梱）
