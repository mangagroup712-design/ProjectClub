# NCS Music Video 追加150本 フル尺サンプリング研究 — ORB完全再現用

調査日: 2026-12-20 / 乃木単独作業。前回研究（サムネ189本＋フレーム20本、`ncs/NCS_RESEARCH.md`）の続編。

## 1. 方法（正直な内訳）

「フル尺視聴」ではない。**フル尺サンプリング**である。内訳:

| 方法 | 本数 | 内容 |
|---|---|---|
| 選定 | **150本** | 公式チャンネル全1,826本リスト（前回取得 `ncs/all_videos.tsv`、新しい順）を150区画に割り、各区画中央付近から1本。**前回189本とは重複ゼロ**（機械照合済み）。尺100〜400秒に限定（ミックス/ショート除外）。投稿年2013〜2026、尺合計8.08時間 |
| 全尺機械計測 | **150本全て** | 240pで一時取得→**全尺8fps**（計232,562フレーム）で円半径・リング輝度・太さ・内側輝度・背景輝度を計測、音声RMS/帯域エネルギー（0.125秒窓）と突き合わせ。1fpsフレーム計29,081枚も保持。**動画ファイルは解析後全て削除** |
| 目視 | 750フレーム＋α | 各動画 尺の10/30/50/70/90% の5フレーム（計750枚）をコンタクトシート15枚で**全て目視**。冒頭/末尾シート（f0〜f5、終了-4〜0秒）は代表2枚＋機械計測全150本、円クロップシートは代表2枚（50本分）目視 |
| 高解像度サブセット | 22本 | 年代層化24本中22本を480pで一時取得（403で2本欠）、大音量部クロップ＋t+0/1/2/4/8秒の連続フレームでドット構造・膜の動きを目視/計測。動画は削除済み |

以下、円が明瞭な142本（95%）の統計。例外8本は§7。直径は全て画面高H比、計測解像度320×180換算。

## 2. 前回知見の確認・修正・新発見（要約）

**確認**（150本でも不変）: 右寄り固定、膨張が主役、1曲1色、スパイク/ストロボ無し、内側ドット、背景は脇役。

**修正**:
1. **膨張の追従は前回提案よりずっと速い**。平滑化時定数の最適値は探索下限（attack 20ms / release 50ms）に張り付き、遅れゼロ。リリース200〜400msという前回提案は遅すぎる。
2. **直径レンジは一段大きい**。無音時でも直径59%Hあり、大音量75%H、p99で80%H。前回「静62→大73、上限76〜80」は下限・上限とも低め。現行実装（直径54%H基準）は明確に小さい。
3. **内側は回転する球面ではない**。ドット格子の「膜（シート）」が円内にクリップされ、波打って掃引する構造。剛体回転は計測でも目視でも無い。
4. **リングのうねりは次数4が支配的**（142本中138本で最大モード）。前回「3〜7個」は「4個」が正解に近い。
5. **リングは大音量で太くならない**。むしろ細くなる（FWHM 5.6→5.0%H）。現行実装の「太さ+25%×env」は逆。

**新発見**:
6. **2023年からフェードイン約3秒が標準化**（2023年以降ほぼ全曲、以前はハードイン）。フェードアウトは全年代なし、最後まで全輝度でハードカット。
7. **色相の曲中変動は中央値0.34度**。セクションで色が変わる曲はゼロ。
8. **駆動信号は低音ではなく全帯域RMS**（相関0.963 vs 低音帯域0.892）。半径はRMSにほぼ線形。

## 3. 幾何と膨張（142本）

- 中心: **cx=0.706W（p10〜p90も0.700〜0.706）、cy=0.500H**。テンプレート固定、年代・ジャンル不変。
- 直径: 静か（RMS下位25%）中央値 **63.6%H** → 大音量（上位25%）**75.3%H**、膨張率中央値 **+18.0%**（p10 +13.4 / p90 +24.2）。
- 全尺パーセンタイル: p10=62.9 / p50=69.0 / p90=76.2 / p99=79.7 %H。
- RMSビン別直径（無音→最大）: RMS 0〜0.02で58.5、0.1で64.1、0.2〜0.3で68.5、0.3〜0.4で72.5、0.4〜0.6で76.6、0.6超で83.1 %H。回帰式 **直径%H ≒ 59.0 + 37.9×RMS**（RMSはフルスケール正規化、曲のp95中央値0.475）。
- つまり無音の「素の円」が直径59%H、通常の大音量で+16%H分膨らむ。膨張は上限で頭打ちになる様子は弱く、ほぼ線形。

### 追従速度・遅れ
- RMSと半径の相関: **中央値0.963**（p10でも0.936、最小0.770）。前回20本の0.875より高い（計測条件の差を含むが、忠実追従は確定）。
- 帯域別相関: 全帯域RMS 0.963 ＞ 低音(20〜150Hz) 0.892 ＞ 中音 0.515 ＞ 高音 0.434。**キック単体ではなく全体の音量**で駆動されている。
- 遅れ: 最適ラグ **0フレーム（0ms）が139/142本**、残り3本は-125ms（半径が先行＝RMS窓の取り方の範囲）。125ms解像度では遅れ検出不能＝実質ゼロ。
- 平滑化時定数フィット: attack最適20ms（133/142本が探索下限）、release最適50ms（141/142本が下限）。**追加の平滑化はほぼ不要**で、RMS窓自体（〜125ms）が平滑化になっている。
- ドロップ段応答（最大RMSジャンプ140本で整列）: 直前比で **+18.4%を最初の125ms以内に到達**し、その後+13〜16%で安定。オーバーシュートは初手のみで、リンギング無し。

## 4. リング

- 太さ（FWHM、グロー込み）: 静時 **5.6%H**（半径比0.173）、大音量時 **5.0%H**。RMSと太さの相関は-0.18。膨張でエネルギーが広がり線は細る。
- ピーク輝度: 静時250/255（ほぼ飽和）、大音量238。相関-0.50。**大音量で明るくならない**（前回確認を150本で再確認）。
- うねり: 円周方向フーリエで **次数4の振幅が中央値3.1%R** と突出（次点の次数1は1.6%R、次数8は1.2%R、他は0.8%前後）。うねりRMS合計3.0%R。目視でもリングの太い部分が約4か所に現れる（膜の折り目が縁に接する位置）。
- 芯は白〜淡色に飽和し、外側に同色グロー。太さは円周方向に大きく不均一（細い所1〜2%H、太いローブで8%H級）で、均一な太さのリングは本物らしくない。

## 5. 内側ドット膜（最重要の構造修正）

高解像度22本＋クロップ目視の結論: 内側は球面ではなく、**規則格子のドットで描かれた膜（シート）が波打って円内を掃引する**。

- ドットは行列格子状に並び、膜の変形で間隔が圧縮・伸長する。折り目・圧縮部でドットが密になり明るい帯になる。膜が縁に接する所がリングの太いローブになる。
- ドット間隔: 480pで約6〜7px（局所最大密度からの換算）＝直径方向に約50個。格子全体では円内に約2,000〜3,000点が見える計算。ドット自体は1〜2px@480pの小点。
- 明るさ分布: 内側平均/リングピーク比は中央値0.16（静時）。半径方向では中心〜0.8Rまでほぼ平坦で、0.8R以遠で急に明るくなる（膜が縁に寄る＋リングのグロー）。「中心が疎で暗い球面」という前回描写は、膜が中心付近に無い瞬間の見え方。
- 動き: **剛体回転なし**。極座標相互相関の最適シフトは全dt（1/2/3/5秒）で中央値0度、相関は0.36→0.27と減衰（その場で形が変わる）。目視でも1秒で膜の形が大きく変わり、2〜4秒周期で掃引・反転する波動。音量との明滅相関は0.14と弱い（膜の動き自体は音に同期して激しくなるが、平均輝度はほぼ一定）。
- 年代差: 古い曲ほど膜がはっきり見え（暗い静止背景＋白/黄/緑の膜）、新しい曲は背景映像が明るく膜は相対的に薄い。ただし構造自体は2014年サンプルでも同一。

## 6. 色・背景・フェード

### 色
- 1曲1色の徹底: 5分位点間の色相ばらつき中央値 **0.34度**（最大でも5.7度）。色変化・色相アニメーションは皆無。
- 分布（142本）: 紫/マゼンタ37、白32、緑21、黄21、シアン10、青10、橙7、赤4。
- 実測パレット（リング芯の中央値RGB）: 紫 #E93AF2 / 白 #F7F9FA / 緑 #7BF72D / 黄 #F6F90F / シアン #44F4F3 / 青 #02A1F6 / 橙 #F57E06 / 赤 #F43021。彩度中央値0.76（白を除けばほぼ純色）。
- 年代推移: 〜2016黄中心、2017〜19緑中心、2020〜紫と白が二大勢力。黄緑は近年激減（2023〜で緑3/49）。

### 背景
- 全年代共通: 写真/映像全面敷き＋暗転、円の内側にも背景が透ける。グラデーションは弱く（右側がやや明るい程度）、靄・粒子は背景写真側の要素で、ビジュアライザ自体の粒子系は無い。
- 年代で激変: 背景輝度（四隅平均）2017〜19年=13 → 2023〜26年=57。背景の動き（左帯フレーム差分）0.13 → 4.43。**2020年頃から静止写真→動く映像**へ移行し、2023年以降は人物・実写・AI風アートの動画背景が主流。内側/リング比も0.09（2017〜19）→0.32（2023〜）と上がるが、これは背景が明るくなった分が大きい。
- 円の幾何・膨張・色運用は背景の変化に一切影響されていない。

### フェード
- フェードイン: **2022年以前はハードイン**（t90中央値0.25秒、最初の1秒から全輝度）。**2023年から約3秒のフェードインが標準**（2023年12/13曲、2024年13/13曲、2025年11/12曲、2026年11/11曲がt90>1.5秒、中央値t90=2.9秒）。黒から全体が浮かび上がる形。
- フェードアウト: **全年代なし**。終了1秒前でも輝度比1.07（むしろ最大級）で、そのままハードカット。アウトロで円が消えていく演出は存在しない。

## 7. 例外パターン（8/150本 = 5.3%）

| 種別 | 本数 | 例 |
|---|---|---|
| 円なし（公式MV） | 1 (0.7%) | #261 Bad Computer - Move Like This (Official Music Video) 2025 |
| 黒リング＋白背景（反転） | 4 (2.7%) | #541 KILLA - Retro Love 2023 / #699 Max Brhon - Redemption 2022 / #1174 Modern Revolt - VOLT 2019 / #1235 Lost Sky - Vision 2019。円の位置・膨張は同じで色だけ黒 |
| 細く淡いリング | 3 (2.0%) | #18 (2026) / #383・#395 Phonk系 (2024)。リングが細く内側膜も弱い |

その他、目視で確認した特殊例: コラボ企画で円が四角にモーフする曲（#285、#322付近）、リリック表示が背景に入る曲。いずれも少数で、テンプレート本流は13年間不変。ジャンル差も小さい（膨張率: Bass House +23%が最大、Dubstep +16%が最小、他は+17〜20%）。

## 8. ORB実装への具体的パラメータ提言

現行 `main.cpp` ORB（R=0.54×(1+0.18env)、回転球面、太さ+25%env、うねり次数5+3）との差分として書く。座標は画面高H基準、NDC換算を併記。

### 幾何・膨張
- 中心: 忠実モード **(0.706W, 0.500H)**。プロジェクター全画面では中央配置も可だが、その場合も直径比は維持。
- 基準直径: **59%H**（半径0.295H、NDC半径0.59）。現行0.54は小さい。
- 膨張: **直径 = 59%H × (1 + 0.30 × level)**、level = RMS / その曲のRMS p95（適応正規化、0〜1）。通常の大音量で75%H、ピークで80%H、上限キャップ84%H。現行ゲイン0.18は不足。
- 駆動信号: 全帯域RMS（低音単体にしない）。RMS窓50〜125ms、**attack時定数20〜30ms / release 50ms**。それ以上の平滑化は本物より鈍くなる。遅れ補償は不要。
- ビート検出のパルスは入れない。連続RMSのみ。

### リング
- 太さ: FWHM **5.6%H固定**（半径比0.17）。大音量で太くしない（むしろ5.0%Hへ微減が本物）。現行の太さ+25%envは外す。
- 円周方向の太さ不均一が必須: 次数4ローブで太く、間は細く。半径うねりは **次数4・振幅3.1%R** を主成分に、次数1（1.6%R）と次数8（1.2%R）を少量。位相はゆっくり漂わせる（膜の動きと連動させるのが理想）。現行の次数5+3・最大5.7%Rは次数も振幅も過剰。
- 輝度: 芯は飽和（250/255級）で一定。大音量で上げない（5%下がるのが本物）。フラッシュ連動禁止。
- 芯の色は純色を白へ寄せて飽和させ、外側に同色グロー（指数減衰）。

### 内側ドット膜（球面から作り替え推奨）
- 構造: 円内にクリップされた**平面ドット格子**（直径方向約50個、格子64×64程度で円内約3,000点）。各点に波動変位 z = A·sin(kx·x + ky·y − ωt) 系の複数波を重ね、投影位置と明るさを変える。圧縮部（ドット密度が上がる所）を明るくすると折り目の帯が出る。
- 明るさ: 平均でリングの15〜20%。中心付近は暗く、0.8R以遠で明るく。ドットサイズ1080pで2〜4px、加算合成。
- 動き: 回転させない（現行rot=0.10rad/sは外す）。波の掃引周期2〜4秒、音量が大きいほど波の振幅・速度を上げるが、平均輝度は変えない（明滅相関0.14）。
- 膜が縁に接する位置でリングを太くすると、次数4ローブと自然に一致する。

### 色・背景・フェード
- 1曲1色固定。パレットは実測8色（§6）。曲の切替/長時間無音でのみ色を変える。白は約23%の頻度で混ぜる。
- 背景: 黒〜極暗色＋同色の淡いビネットまで。写真・粒子・靄は不要。2023年以降の本物は明るい動画背景だが、プロジェクター用途では暗背景の方が円が立つ（古典NCS寄り）。
- フェード: モード開始時に**約3秒のフェードイン**（2023年以降の本物）。終了・切替時のフェードアウトは無し（ハードカット）が本物だが、実用上は短いフェードアウトを付けても違和感は小さいはず（ここは本物と実用のトレードオフ）。

### 優先順位（再現の効き順）
1. 直径59%H基準＋ゲイン0.30＋高速追従（attack20ms/release50ms）の膨張
2. 次数4ローブの太さ不均一リング（FWHM5.6%H、輝度一定）
3. ドット膜（回転球面の廃止）
4. 1曲1色・実測パレット
5. 3秒フェードイン

## 9. 成果物ファイル

- 本ファイル末尾: 150本リスト（年代/ジャンル/色/計測値/URL）
- `ncs150/work/measurements150.csv` — 150本の全計測値
- `ncs150/work/aggregate.txt` — 集計統計の生出力
- `ncs150/work/sheets/` — 目視用コンタクトシート（5分位点15枚、冒頭/末尾15枚、クロップ6枚）
- `ncs150/work/hires/` — 高解像度22本のクロップ・連続フレームシート
- `ncs150/work/out/*.json` — 動画ごとの全計測（分位点色、ドロップ応答、うねりモード等）
- `ncs150/work/frames/` — 研究用一時フレーム（再配布しないこと）。動画ファイル自体は全て削除済み

## 10. 150本リストと計測表

直径静→大はRMS下位25%/上位25%の中央値、lagは125ms単位、リング幅は静時FWHM、内側/リングは静時輝度比、fadein t90は冒頭で輝度90%到達秒。

| # | 年 | ジャンル | 色 | 直径静→大 %H | 膨張% | 相関RMS | lag | リング幅%H | 内側/リング | fadein t90 | 動画 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 6 | 2026 | Trap | 緑 | 63→74 | 17 | 0.96 | 0 | 5.6 | 0.04 | 3.1 | [c8o - wasting days / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=w6kcXbhShQQ) |
| 18 | 2026 | Outsider House | 白 | 69→84 | 20 | 0.97 | 0 | 5.0 | 0.90 | 5.2 | [1aevne, baby.murcielaga - i just like you / Outsider House / NCS - Cop](https://www.youtube.com/watch?v=gvvMAxH3yV4) |
| 30 | 2026 | Outsider House | 白 | 65→77 | 19 | 0.97 | 0 | 5.6 | 0.16 | 2.9 | [IYCE MANN - DÉVOTION / Outsider House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=flRxJoSwxgc) |
| 42 | 2026 | House | 白 | 63→78 | 24 | 0.97 | 0 | 5.0 | 0.66 | 3.1 | [Silver Bullet - NOBODY ELSE / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=5R3UPTNDBoM) |
| 54 | 2026 | Garage | 白 | 63→78 | 23 | 0.97 | 0 | 5.0 | 0.31 | 2.9 | [Lynxie, Pat - LABELS / Garage / NCS - Copyright Free Music](https://www.youtube.com/watch?v=E10WE3Q_aDg) |
| 66 | 2026 | House | 白 | 65→77 | 18 | 0.97 | 0 | 4.4 | 0.73 | 2.9 | [Sace, defyer - jandro / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=0vdupUkLWw4) |
| 79 | 2026 | House | 黄 | 64→76 | 19 | 0.98 | 0 | 5.6 | 0.09 | 3.2 | [2frers - FLIRT LIGHTS / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=EHUAVNZQWd8) |
| 91 | 2026 | Witch House | 白 | 66→73 | 10 | 0.94 | 0 | 6.7 | 0.48 | 3.2 | [It’s Different, Staarz - BadBoyHeaven / Witch House / NCS - Copyright ](https://www.youtube.com/watch?v=w5D2ktU8Re4) |
| 103 | 2026 | Midtempo Bass | シアン | 65→74 | 15 | 0.98 | 0 | 4.4 | 0.45 | 3.2 | [Cyazon - Voyage / Midtempo Bass / NCS - Copyright Free Music](https://www.youtube.com/watch?v=-zwRFywD3j4) |
| 114 | 2026 | Witch House | 白 | 63→79 | 24 | 0.98 | 0 | 6.1 | 0.03 | 3.0 | [Rameses B, eerie - Gamble / Witch House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=3rkKiyG7nKU) |
| 127 | 2026 | Cloud Rap | 白 | 65→85 | 31 | 0.97 | 0 | 5.6 | 0.46 | 2.1 | [AIM - money talks right / Cloud Rap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=jRcpVIG4Ds0) |
| 139 | 2026 | Witch House | 白 | 61→68 | 11 | 0.98 | 0 | 5.6 | 0.10 | 3.4 | [Aditya Sharma - VANDALI / Witch House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=ysr9MtXNJWo) |
| 152 | 2025 | Melodic House | 黄 | 64→77 | 20 | 0.97 | 0 | 5.6 | 0.45 | 2.9 | [Sam Day, Zeli - SPINNING / Melodic House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=Bq1U3ctq-9Q) |
| 164 | 2025 | Funk | 白 | 65→76 | 16 | 0.97 | 0 | 5.6 | 0.35 | 2.1 | [MXZI, Deno - FAVELA / Funk / NCS x Mixtape Madness - Copyright Free Mu](https://www.youtube.com/watch?v=mtjOMC19gTw) |
| 176 | 2025 | Future Trap | 白 | 62→71 | 13 | 0.85 | 0 | 6.1 | 0.34 | 3.0 | [Warriyo, Laura Brehm - Blindfold / Future Trap / NCS - Copyright Free ](https://www.youtube.com/watch?v=uNRX08JOt6c) |
| 187 | 2025 | Future Bass | 紫 | 62→73 | 17 | 0.97 | 0 | 6.1 | 0.18 | 3.0 | [Justin OH, Jantine - Funeral / Future Bass / NCS - Copyright Free Musi](https://www.youtube.com/watch?v=vD9ft_uFYHc) |
| 200 | 2025 | Future Bass | 紫 | 62→74 | 18 | 0.98 | 0 | 5.6 | 0.15 | 2.8 | [Nolan van Lith - did it mean forever / Future Bass / NCS - Copyright F](https://www.youtube.com/watch?v=mjQ3nM3J-hM) |
| 212 | 2025 | Drumstep | 赤 | 66→74 | 13 | 0.95 | 0 | 6.1 | 0.12 | 3.4 | [Mazare, Fluorescents - The Sound / Drumstep / NCS - Copyright Free Mus](https://www.youtube.com/watch?v=7wIHeJ78Axc) |
| 225 | 2025 | Melodic Dubstep | 青 | 64→77 | 21 | 0.97 | 0 | 5.6 | 0.17 | 3.4 | [Justin OH, BOTCASH, Prong - Ghost Of Me / Melodic Dubstep / NCS - Copy](https://www.youtube.com/watch?v=ipyQFp1PRt8) |
| 237 | 2025 | Future House | 紫 | 65→81 | 23 | 0.98 | 0 | 5.6 | 0.56 | - | [Bad Computer - Can't Heal You / Future House / NCS - Copyright Free Mu](https://www.youtube.com/watch?v=iw0sC4Cj3HE) |
| 249 | 2025 | Hyperpop | 橙 | 63→72 | 14 | 0.96 | 0 | 5.6 | 0.45 | 2.0 | [kitz - cut you off / Hyperpop / NCS - Copyright Free Music](https://www.youtube.com/watch?v=MQ_S8XroXAo) |
| 261 | 2025 | Tech House | 紫 | 70→74 | 5 | 0.10 | 15 | 17.2 | 0.67 | 1.5 | [Bad Computer - Move Like This (Official Music Video) / Tech House / NC](https://www.youtube.com/watch?v=x2r6J3EcKW8) |
| 273 | 2025 | DnB | 紫 | 65→80 | 22 | 0.97 | 0 | 6.1 | 0.20 | 2.0 | [ThatBehavior - Back Again / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=Jx02XQTz2LU) |
| 285 | 2025 | Discoplug | 緑 | 58→73 | 27 | 0.90 | 0 | 7.8 | 0.56 | 2.9 | [Zachz Winner, Фрози, Joyful - Boogie / Discoplug / NCS - Copyright Fre](https://www.youtube.com/watch?v=kbfhyc5_y3U) |
| 297 | 2025 | DnB | 紫 | 61→72 | 18 | 0.98 | 0 | 3.9 | 0.64 | 2.0 | [Cartoon, Kristjan Järvi, Kitty Florentine & Nordic Pulse - On The Brea](https://www.youtube.com/watch?v=Y4RJaSI-gN4) |
| 310 | 2024 | DnB | 紫 | 63→71 | 12 | 0.96 | 0 | 6.7 | 0.08 | 2.1 | [Rameses B & eerie - What You Did / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=M7B6k2Tsh5w) |
| 322 | 2024 | House | 黄 | 60→70 | 16 | 0.95 | 0 | 6.7 | 0.33 | 1.8 | [Tobu & Diviners - Geometry / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=pJUn7EZNPEc) |
| 334 | 2024 | DnB | 紫 | 62→75 | 21 | 0.98 | 0 | 5.6 | 0.34 | 2.0 | [Slushii & sapientdream - Break My Heart / DnB / NCS - Copyright Free M](https://www.youtube.com/watch?v=YzGDd2YS95U) |
| 347 | 2024 | DnB | 紫 | 64→73 | 16 | 0.96 | 0 | 5.6 | 0.27 | 2.1 | [Rameses B - Like Rain / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=f_ic3yjAIgg) |
| 359 | 2024 | Melodic Dubstep | シアン | 63→74 | 17 | 0.96 | 0 | 5.6 | 0.15 | 11.9 | [Chime - Win & Lose / Melodic Dubstep / NCS13 - Copyright Free Music](https://www.youtube.com/watch?v=A_wZgdwUQZE) |
| 371 | 2024 | Drumstep | 赤 | 63→76 | 22 | 0.97 | 0 | 5.6 | 0.02 | 14.5 | [Unlike Pluto - Time Is Eating / Drumstep / NCS13 - Copyright Free Musi](https://www.youtube.com/watch?v=Xz2fDknGVZs) |
| 383 | 2024 | Phonk | シアン | 63→76 | 20 | 0.97 | 0 | 2.2 | 0.78 | 1.9 | [Rameses B & eerie - OFFLINE / Phonk / NCS - Copyright Free Music](https://www.youtube.com/watch?v=_s7iMASihSQ) |
| 395 | 2024 | Brazilian Phonk | シアン | 68→83 | 23 | 0.70 | 0 | 2.2 | 0.69 | 1.4 | [Emin Nilsen & Kamran747 - BANDIDO FUNK / Brazilian Phonk / NCS - Copyr](https://www.youtube.com/watch?v=ZRqRa89Eovs) |
| 407 | 2024 | Drumstep | 赤 | 62→72 | 16 | 0.98 | 0 | 5.6 | 0.08 | 2.0 | [Skybreak & Keepsake - Comet / Drumstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=kF8z4fO22z0) |
| 420 | 2024 | House | 黄 | 65→75 | 17 | 0.97 | 0 | 5.0 | 0.54 | 2.5 | [Spicyverse - Vibe / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=dm0S-Fbq4Qs) |
| 432 | 2024 | Electronic | 白 | 63→82 | 30 | 0.98 | 0 | 5.6 | 0.19 | 1.9 | [MANSHN - Code / Electronic / NCS - Copyright Free Music](https://www.youtube.com/watch?v=4PJ7dhz2HfQ) |
| 444 | 2024 | Techno | 紫 | 63→78 | 24 | 0.96 | 0 | 5.0 | 0.36 | 2.0 | [Zeli - Only The Fallen / Techno / NCS - Copyright Free Music](https://www.youtube.com/watch?v=HipT91U3ujA) |
| 456 | 2024 | Mid Tempo | シアン | 65→76 | 16 | 0.96 | 0 | 5.6 | 0.15 | 2.0 | [Tomatow & SagaB & Adam Putra - Throne / Mid Tempo / NCS - Copyright Fr](https://www.youtube.com/watch?v=Gwi3zd7KnAo) |
| 468 | 2024 | Alternative Dance | 橙 | 62→76 | 22 | 0.98 | 0 | 5.6 | 0.31 | 1.9 | [Clarx & Shiah Maisel - Pull Me In (feat. M.I.M.E) / Alternative Dance ](https://www.youtube.com/watch?v=fUcaF6jNo9w) |
| 479 | 2024 | Jump Up DnB | 紫 | 64→82 | 27 | 0.98 | 0 | 6.1 | 0.35 | 2.9 | [Jonth - WHAT / Jump Up DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=6PLWDsSZ_UE) |
| 492 | 2023 | Synthwave | シアン | 63→67 | 7 | 0.83 | 0 | 5.6 | 0.33 | 3.6 | [JNATHYN x Bryan Andrew Medina - Clockwork / Synthwave / NCS - Copyrigh](https://www.youtube.com/watch?v=eUb4XPIMdkg) |
| 505 | 2023 | Garage House | 黄 | 64→74 | 17 | 0.98 | 0 | 6.1 | 0.26 | 3.1 | [Sam Day - BABY / Garage House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=e5DIBb6A02k) |
| 517 | 2023 | House | 黄 | 62→77 | 24 | 0.97 | 0 | 5.6 | 0.19 | 3.0 | [LAADS - Bad Girl / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=86GVdFyPVi4) |
| 528 | 2023 | Bass House | 紫 | 63→79 | 26 | 0.96 | 0 | 5.6 | 0.21 | 3.4 | [Kage - Commotion / Bass House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=4E9dKkqtUwk) |
| 541 | 2023 | Electronic Pop | 橙 | -→- | - | - | - | - | - | 4.6 | [KILLA - Retro Love / Electronic Pop / NCS - Copyright Free Music](https://www.youtube.com/watch?v=mSEIigOpJmM) |
| 553 | 2023 | Electronic Pop | 橙 | 61→71 | 15 | 0.97 | 0 | 5.0 | 0.47 | 2.9 | [Raude - paradise (feat. Ntsika) / Electronic Pop / NCS - Copyright Fre](https://www.youtube.com/watch?v=qijbn1Fcq_I) |
| 565 | 2023 | DnB | 紫 | 62→76 | 22 | 0.98 | 0 | 5.6 | 0.20 | 3.1 | [T & Sugah - TumDaDaDum / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=F5onIgMSyVg) |
| 578 | 2023 | Future Bass | 紫 | 62→75 | 21 | 0.98 | 0 | 5.6 | 0.42 | 0.1 | [Josh Rubin - Black and White / Future Bass / NCS - Copyright Free Musi](https://www.youtube.com/watch?v=AIEWd-vAz6k) |
| 590 | 2023 | DnB | 紫 | 64→79 | 24 | 0.97 | 0 | 5.6 | 0.47 | 2.9 | [Blooom - Drowning / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=BE3kh6sM7-s) |
| 602 | 2023 | DnB | 紫 | 65→77 | 18 | 0.96 | 0 | 5.0 | 0.44 | 3.2 | [Andromedik & Pirapus - Ride or Die (ft. Indy Skies) / DnB / NCS - Copy](https://www.youtube.com/watch?v=nS9dImtaqLk) |
| 614 | 2023 | Phonk | シアン | 69→87 | 26 | 0.98 | 0 | 3.3 | 0.40 | 3.1 | [Rxm リム - CONNECTION / Phonk / NCS - Copyright Free Music](https://www.youtube.com/watch?v=wSY6nDCSAtk) |
| 626 | 2023 | Future Bass | シアン | 61→74 | 20 | 0.98 | 0 | 5.6 | 0.19 | 3.2 | [Akacia - Electric / Future Bass / NCS - Copyright Free Music](https://www.youtube.com/watch?v=DmwyO9GfL2Y) |
| 638 | 2023 | Bass House | 黄 | 66→77 | 16 | 0.95 | 0 | 5.6 | 0.37 | 3.1 | [More Plastic & URBANO - Psycho / Bass House / NCS - Copyright Free Mus](https://www.youtube.com/watch?v=-QKgzYTPSEo) |
| 651 | 2023 | Trap | 緑 | 67→80 | 18 | 0.96 | 0 | 5.6 | 0.32 | 3.1 | [ReauBeau - For You (feat. Eline Mann) / Trap / NCS - Copyright Free Mu](https://www.youtube.com/watch?v=NsfEOJk8Aho) |
| 663 | 2022 | DnB | 紫 | 63→75 | 18 | 0.96 | 0 | 5.6 | 0.14 | 3.1 | [Lennart Schroot - Fata Morgana / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=yL6KLRwfhQg) |
| 674 | 2022 | DnB | 紫 | 66→74 | 12 | 0.95 | 0 | 5.6 | 0.38 | 3.1 | [Wiguez, Vizzen, Maestro Chives - Running Wild / DnB / NCS - Copyright ](https://www.youtube.com/watch?v=SztA0gUsvOw) |
| 687 | 2022 | Melodic Dubstep | シアン | 69→79 | 15 | 0.94 | 0 | 5.6 | 0.28 | 3.1 | [Guy Arthur - Runaway / Melodic Dubstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=TH6jeGrmoVs) |
| 699 | 2022 | Bass House | 白 | -→- | - | - | - | - | - | - | [Max Brhon - Redemption / Bass House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=cTP5xmV5ejI) |
| 712 | 2022 | DnB | 紫 | 65→78 | 20 | 0.99 | 0 | 5.0 | 0.42 | 0.1 | [borne - Out Of Here / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=QX481LxBBls) |
| 724 | 2022 | Drumstep | 赤 | 62→73 | 17 | 0.96 | 0 | 5.0 | 0.14 | 0.1 | [Jim Yosef - Samurai / Drumstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=EZUPEoj3Qjs) |
| 736 | 2022 | Midtempo Bass | 白 | 66→75 | 13 | 0.95 | 0 | 5.0 | 0.24 | 0.1 | [RDLS & Facading - Come Alive / Midtempo Bass / NCS - Copyright Free Mu](https://www.youtube.com/watch?v=565_LCn_kgs) |
| 748 | 2022 | Trap | 緑 | 63→81 | 29 | 0.99 | 0 | 5.6 | 0.19 | 0.1 | [Simbai & Frizzy The Streetz - Set Me Free / Trap / NCS - Copyright Fre](https://www.youtube.com/watch?v=QwNb-yJmngs) |
| 759 | 2022 | Melodic Dubstep | シアン | 62→80 | 28 | 0.98 | 0 | 5.6 | 0.15 | 0.1 | [Papa Khan - I GOT YOU / Melodic Dubstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=pUtY5WUnvdc) |
| 772 | 2022 | Future Trap | 白 | 64→78 | 21 | 0.96 | 0 | 5.6 | 0.13 | 0.2 | [Jay Eskar - To The Top (feat. Srikar) / Future Trap / NCS - Copyright ](https://www.youtube.com/watch?v=5VYI_S8WP7M) |
| 785 | 2022 | Electronic | 緑 | 64→76 | 19 | 0.97 | 0 | 5.0 | 0.24 | 0.1 | [QR - XXI / Electronic / NCS - Copyright Free Music](https://www.youtube.com/watch?v=gR2irrU9Xeo) |
| 797 | 2022 | Trap | 緑 | 67→73 | 10 | 0.96 | 0 | 5.0 | 0.20 | 0.1 | [Goodknight. - Freedom / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=zvrMzRVtj1s) |
| 809 | 2022 | ? | 橙 | 63→75 | 20 | 0.98 | 0 | 5.0 | 0.12 | 0.2 | [Icehunt - Back To Time (with Broad Run, Arnie Woods & Ethan Heckard) [](https://www.youtube.com/watch?v=9Wqz3RMW5Y0) |
| 821 | 2022 | ? | 白 | 62→70 | 13 | 0.96 | 0 | 5.6 | 0.12 | 0.2 | [Dwonji - COME UP [NCS Release]](https://www.youtube.com/watch?v=NN1z7yKOzTs) |
| 833 | 2021 | Future Bounce | 紫 | 63→75 | 19 | 0.97 | 0 | 5.6 | 0.01 | 0.2 | [Dirty Palm & Benix - Legacy / Future Bounce / NCS - Copyright Free Mus](https://www.youtube.com/watch?v=440Ap8pBuqQ) |
| 845 | 2021 | Future House | 黄 | 66→80 | 21 | 0.97 | 0 | 5.0 | 0.25 | 0.2 | [Sam Ourt & FERGO - Love Me / Future House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=gB_TIdfqqo0) |
| 858 | 2021 | Trap | 緑 | 63→73 | 16 | 0.96 | 0 | 5.6 | 0.15 | 0.2 | [Le Malls - FOR YOU / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=K_e3qggLdKs) |
| 869 | 2021 | Electronic | 白 | 65→77 | 19 | 0.97 | 0 | 5.6 | 0.16 | 0.2 | [Abstrakt - U / Electronic / NCS - Copyright Free Music](https://www.youtube.com/watch?v=BJP9aV2J83s) |
| 882 | 2021 | Future House | 紫 | 68→81 | 20 | 0.96 | 0 | 5.6 | 0.07 | 0.2 | [THYKIER - Station 2 / Future House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=AssxzJCFl24) |
| 894 | 2021 | DnB | 紫 | 64→73 | 15 | 0.95 | 0 | 5.0 | 0.28 | 0.1 | [Egzod & Maestro Chives - Royalty (ft. Neoni) (Wiguez & Alltair Remix) ](https://www.youtube.com/watch?v=OhX8GC3mm74) |
| 906 | 2021 | Future House | 白 | 62→71 | 15 | 0.94 | 0 | 5.6 | 0.08 | 0.2 | [Time To Talk - Bittersweet (feat. Roses) / Future House / NCS - Copyri](https://www.youtube.com/watch?v=RdAPevFwfmE) |
| 919 | 2021 | Electronic | 白 | 62→72 | 16 | 0.96 | 0 | 5.6 | 0.05 | 0.2 | [Abandoned & GalaxyTones - Luna (feat. DNAKM) / Electronic / NCS - Copy](https://www.youtube.com/watch?v=P__8oculr0o) |
| 931 | 2021 | DnB | 紫 | 64→78 | 22 | 0.98 | 0 | 5.0 | 0.12 | 0.2 | [More Plastic x hayve - Feel Alive / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=VVEssTuPj6g) |
| 943 | 2021 | Trap | 緑 | 65→75 | 16 | 0.94 | 0 | 5.6 | 0.13 | 4.6 | [DISTO & Todd Helder - DISTODD / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=Cy35h6DF8hY) |
| 955 | 2021 | Future Bass | 白 | 65→76 | 17 | 0.97 | 0 | 5.6 | 0.14 | 0.2 | [N3WPORT & Meggie York - Runaway / Future Bass / NCS - Copyright Free M](https://www.youtube.com/watch?v=i6WvvstJ-Dw) |
| 967 | 2021 | ? | 黄 | 63→73 | 16 | 0.96 | 0 | 5.0 | 0.31 | 0.2 | [Electro-Light & Shiah Maisel - Letter [NCS Release]](https://www.youtube.com/watch?v=LIvSF0fQPJc) |
| 979 | 2021 | ? | 青 | 64→73 | 14 | 0.95 | 0 | 5.0 | 0.15 | 0.2 | [Abandoned & Shiah Maisel - Finally Healing [NCS Release]](https://www.youtube.com/watch?v=hkas1m6m9AQ) |
| 992 | 2020 | Hardstyle | 白 | 65→73 | 13 | 0.96 | 0 | 5.6 | 0.05 | 0.2 | [NIVIRO - Demons / Hardstyle / NCS - Copyright Free Music](https://www.youtube.com/watch?v=PbEGWtcUnK0) |
| 1004 | 2020 | Trap | 緑 | 63→80 | 26 | 0.98 | 0 | 5.6 | 0.27 | 0.2 | [Unknown Brain - Jungle of Love (ft. Glaceo) / Trap / NCS - Copyright F](https://www.youtube.com/watch?v=ohymkBe4zhg) |
| 1016 | 2020 | DnB | 紫 | 66→78 | 18 | 0.94 | 0 | 5.6 | 0.17 | 0.2 | [Rogers & Dean - Jungle / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=QnL5P0tFkwM) |
| 1028 | 2020 | Bass House | 白 | 63→80 | 28 | 0.95 | 0 | 5.6 | 0.00 | 0.2 | [Drolood - Break It / Bass House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=QW7e4JJwy0Q) |
| 1040 | 2020 | ? | 青 | 63→75 | 19 | 0.96 | 0 | 5.6 | 0.09 | 0.2 | [Abandoned, InfiNoise & Mendum  - See You at the End (feat. Brenton Mat](https://www.youtube.com/watch?v=Qj2seyOEKG0) |
| 1052 | 2020 | Future House | 紫 | 65→75 | 15 | 0.92 | 0 | 5.6 | 0.10 | 0.2 | [Jone - Everything / Future House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=_0YtVIMWrac) |
| 1065 | 2020 | Future House | 紫 | 65→78 | 21 | 0.96 | 0 | 5.6 | 0.00 | 0.2 | [Teyeq - Demons / Future House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=RQ5IkSeMQbc) |
| 1077 | 2020 | Melodic Dubstep | 青 | 64→76 | 19 | 0.95 | 0 | 5.6 | 0.04 | 0.2 | [Au5 - Interstellar (feat. Danyka Nadeau) / Melodic Dubstep / NCS - Cop](https://www.youtube.com/watch?v=lIOcVJGd1Sk) |
| 1089 | 2020 | Dubstep | 青 | 69→76 | 10 | 0.94 | 0 | 5.0 | 0.17 | 0.2 | [More Plastic - Razor / Dubstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=CNFZS-DQwBo) |
| 1100 | 2020 | Melodic Dubstep | 青 | 65→77 | 19 | 0.95 | 0 | 5.6 | 0.09 | 0.2 | [Jim Yosef x ROY KNOX - Sun Goes Down / Melodic Dubstep / NCS - Copyrig](https://www.youtube.com/watch?v=Hois2F0Jy2Y) |
| 1113 | 2020 | Trap | 白 | 64→77 | 20 | 0.97 | 0 | 5.6 | 0.24 | 0.2 | [Ascence - Without You / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=aRWKi18SuHk) |
| 1125 | 2020 | House | 白 | 64→75 | 17 | 0.96 | 0 | 5.6 | 0.12 | 0.2 | [NIVIRO - The Labyrinth / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=4S0shEqJ8Vc) |
| 1138 | 2020 | Future House | 紫 | 66→79 | 19 | 0.97 | 0 | 5.6 | 0.05 | 0.2 | [Anixto - Ride or Die / Future House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=EpREvrcOKjQ) |
| 1150 | 2019 | Electronic Pop | 橙 | 62→71 | 15 | 0.95 | 0 | 5.6 | 0.13 | 0.2 | [Halvorsen - CTRL Z / Electronic Pop / NCS - Copyright Free Music](https://www.youtube.com/watch?v=QBkh8TRL194) |
| 1162 | 2019 | Dubstep | 青 | 62→74 | 18 | 0.96 | 0 | 5.6 | 0.06 | 0.2 | [The Arcturians & hayve - Bit By Bit / Dubstep / NCS - Copyright Free M](https://www.youtube.com/watch?v=AL6Rbk1CoEY) |
| 1174 | 2019 | Bass House | 白 | -→- | - | - | - | - | - | 0.1 | [Modern Revolt - VOLT / Bass House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=wA4AmHgPu9Y) |
| 1186 | 2019 | Bass | 白 | 63→74 | 18 | 0.97 | 0 | 5.6 | 0.12 | 0.2 | [Max Brhon - Cyberpunk / Bass / NCS - Copyright Free Music](https://www.youtube.com/watch?v=iqoNoU-rm14) |
| 1198 | 2019 | Synthwave | 白 | 66→75 | 14 | 0.93 | 0 | 5.6 | 0.47 | 0.2 | [Anna Yvette - Red Line / Synthwave / NCS - Copyright Free Music](https://www.youtube.com/watch?v=VrDD2GSNs_I) |
| 1210 | 2019 | Bass House | 紫 | 65→80 | 24 | 0.96 | 0 | 5.6 | 0.09 | 0.2 | [WATEVA - dead! / Bass House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=BHm6nBZ2I5o) |
| 1223 | 2019 | Trap | 緑 | 65→76 | 17 | 0.94 | 0 | 5.6 | 0.06 | 0.2 | [Vosai - Love Of My Life / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=xVWBM3Jn_kU) |
| 1235 | 2019 | Dubstep | 白 | -→- | - | - | - | - | - | 0.5 | [Lost Sky - Vision / Dubstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=7RU1l8GtGOc) |
| 1247 | 2019 | House | 黄 | 63→73 | 16 | 0.96 | 0 | 5.6 | 0.15 | 0.2 | [NIVIRO - Flashes / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=I8TyTCZ_5jI) |
| 1259 | 2019 | ? | 紫 | 64→75 | 16 | 0.92 | 0 | 5.6 | 0.03 | 0.2 | [Approaching Nirvana & Alex Holmes - Darkness Comes [NCS Release]](https://www.youtube.com/watch?v=NxpmN_f7AbY) |
| 1272 | 2019 | ? | 緑 | 64→74 | 15 | 0.95 | 0 | 5.6 | 0.15 | 0.2 | [Ascence - Rules [NCS Release]](https://www.youtube.com/watch?v=GxobnOtrW10) |
| 1284 | 2018 | Trap | 緑 | 67→74 | 10 | 0.93 | 0 | 5.6 | 0.13 | 5.2 | [Egzod - Departure (feat. evOke) / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=K8mYKBWLdnQ) |
| 1296 | 2018 | Future Bass | 緑 | 64→76 | 19 | 0.97 | 0 | 5.6 | 0.06 | 0.2 | [Mike Vallas, Jagsy & quaggin. - Left My Heart In Pain / Future Bass / ](https://www.youtube.com/watch?v=hiK6LkKsqpo) |
| 1308 | 2018 | Dubstep | 紫 | 65→79 | 21 | 0.96 | 0 | 5.6 | 0.05 | 0.2 | [Focus Fire - Mirage / Dubstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=j45OFioRR5Y) |
| 1320 | 2018 | Progressive House | 黄 | 64→75 | 18 | 0.96 | 0 | 5.6 | 0.06 | 0.2 | [RMCM & James Roche - Diamonds (feat. Micah Martin) / Progressive House](https://www.youtube.com/watch?v=NN9upfPLD0U) |
| 1331 | 2018 | Future House | 黄 | 65→75 | 15 | 0.95 | 0 | 5.6 | 0.10 | 0.2 | [NIVIRO - I Just Wanna / Future House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=5yUZUbBNFn8) |
| 1345 | 2018 | Future Bass | 白 | 64→72 | 14 | 0.94 | 0 | 5.6 | 0.18 | 0.2 | [Marin Hoxha & Chris Linton - With You / Future Bass / NCS - Copyright ](https://www.youtube.com/watch?v=mDu9fnZ4YrY) |
| 1357 | 2018 | Trap | 緑 | 66→78 | 17 | 0.95 | 0 | 5.6 | 0.08 | 0.2 | [Mountkid - Dino / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=Au6fH-6xrEU) |
| 1369 | 2018 | Future House | 紫 | 67→77 | 14 | 0.94 | 0 | 5.0 | 0.30 | 0.2 | [Domastic - Forever / Future House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=TLZNQ6aWy4U) |
| 1381 | 2018 | DnB | 紫 | 66→76 | 15 | 0.95 | 0 | 5.6 | 0.09 | 0.2 | [Rameses B - Story / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=mfEDa8kGmgY) |
| 1393 | 2018 | ? | 黄 | 65→76 | 17 | 0.94 | 0 | 5.6 | 0.02 | 0.2 | [CØDE - Get The Party [NCS Release]](https://www.youtube.com/watch?v=U6Cb6-EdaF8) |
| 1405 | 2018 | ? | 緑 | 66→74 | 13 | 0.90 | 0 | 5.6 | 0.05 | 0.2 | [Egzod - Mirage (feat. Leo The Kind) [NCS Release]](https://www.youtube.com/watch?v=jrnUNG9vgZM) |
| 1418 | 2017 | Bass House | 紫 | 64→78 | 22 | 0.92 | 0 | 5.0 | 0.07 | 0.2 | [Axollo - Burn It / Bass House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=0ApCDO_WquI) |
| 1430 | 2017 | Trap | 緑 | 63→78 | 24 | 0.97 | 0 | 5.6 | 0.04 | 0.2 | [Zookeepers & Heuse - Mercury / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=bLcdhpjKo9E) |
| 1441 | 2017 | Future House | 黄 | 65→76 | 18 | 0.98 | 0 | 5.6 | 0.16 | 0.2 | [Raven & Kreyn - Call Me Again / Future House / NCS - Copyright Free Mu](https://www.youtube.com/watch?v=EmBs5Qm06cw) |
| 1454 | 2017 | Future Bass | 白 | 63→75 | 19 | 0.95 | 0 | 5.6 | 0.13 | 0.2 | [Halcyon - Runaway (feat. Valentina Franco) / Future Bass / NCS - Copyr](https://www.youtube.com/watch?v=dML91GqvjSQ) |
| 1466 | 2017 | Future Trap | 緑 | 63→78 | 25 | 0.99 | 0 | 6.1 | 0.10 | 0.2 | [Unknown Brain - Inspiration (feat. Aviella) / Future Trap / NCS - Copy](https://www.youtube.com/watch?v=aCH1eyWq9B0) |
| 1478 | 2017 | Trap | 緑 | 63→74 | 17 | 0.95 | 0 | 5.6 | 0.03 | 0.2 | [T-Mass - Bow and Arrow / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=xzX4PWZT3A0) |
| 1491 | 2017 | Trap | 緑 | 65→78 | 20 | 0.98 | 0 | 5.6 | 0.09 | 0.2 | [Unknown Brain - MATAFAKA (feat. Marvin Divine) / Trap / NCS - Copyrigh](https://www.youtube.com/watch?v=AlXfbVpDUdo) |
| 1503 | 2017 | Electronic | 白 | 65→79 | 21 | 0.77 | -1 | 5.6 | 0.08 | 0.2 | [Four Eyes - Psycho / Electronic / NCS - Copyright Free Music](https://www.youtube.com/watch?v=Gl7VSucm3BY) |
| 1515 | 2017 | Trap | シアン | 64→76 | 20 | 0.96 | 0 | 5.6 | 0.10 | 0.2 | [Unknown Brain - Perseus (feat. Chris Linton) / Trap / NCS - Copyright ](https://www.youtube.com/watch?v=vAMexKKYaG8) |
| 1527 | 2017 | ? | 白 | 62→74 | 20 | 0.83 | -1 | 5.6 | 0.33 | 0.2 | [Uplink - Crying Over You [NCS Release]](https://www.youtube.com/watch?v=bITDZRzrznc) |
| 1539 | 2017 | ? | 橙 | 63→76 | 21 | 0.98 | 0 | 5.6 | 0.11 | 0.2 | [JJD - Future [NCS Release]](https://www.youtube.com/watch?v=n1ddqXIbpa8) |
| 1551 | 2017 | ? | 白 | 64→76 | 18 | 0.98 | 0 | 5.0 | 0.16 | 0.2 | [Voicians - Seconds [NCS Release]](https://www.youtube.com/watch?v=8cuMg3Hqxzo) |
| 1564 | 2016 | DnB | 紫 | 62→74 | 20 | 0.97 | 0 | 6.1 | 0.06 | 0.2 | [Axollo - Moonstruck / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=mf9UlOVMXLE) |
| 1576 | 2016 | Hardstyle | 白 | 64→72 | 12 | 0.95 | 0 | 5.6 | 0.16 | 0.2 | [ElementD - Fallin' (feat. Micah Martin) / Hardstyle / NCS - Copyright ](https://www.youtube.com/watch?v=q_mWaeZu9GU) |
| 1588 | 2016 | Dubstep | 青 | 63→73 | 16 | 0.95 | 0 | 5.6 | 0.04 | 0.2 | [Chime & Adam Tell - Whole / Dubstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=mDulNkJC1CE) |
| 1600 | 2016 | Trap | 緑 | 63→78 | 24 | 0.98 | 0 | 5.6 | 0.07 | 0.2 | [ÉWN & Whogaux - Start That Fire / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=ACFvhTR__OI) |
| 1612 | 2016 | DnB | 紫 | 63→74 | 18 | 0.97 | 0 | 5.6 | 0.08 | 0.2 | [Futuristik - Little Bit (feat. Sethh) / DnB / NCS - Copyright Free Mus](https://www.youtube.com/watch?v=0gxIZLHBxBQ) |
| 1625 | 2016 | Progressive House | 黄 | 62→73 | 18 | 0.96 | 0 | 5.6 | 0.10 | 0.2 | [Unison - Translucent / Progressive House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=yPPuloAGvwA) |
| 1637 | 2016 | Jersey Club | 白 | 64→78 | 21 | 0.97 | 0 | 5.6 | 0.25 | 0.2 | [Razihel - Love U / Jersey Club / NCS - Copyright Free Music](https://www.youtube.com/watch?v=OJBxNA8cX-E) |
| 1649 | 2016 | ? | 白 | 62→73 | 18 | 0.95 | 0 | 5.6 | 0.06 | 0.2 | [Desembra - Hit 'Em [NCS Release]](https://www.youtube.com/watch?v=paGOde3BO1Q) |
| 1661 | 2015 | Progressive House | 黄 | 64→74 | 15 | 0.90 | 0 | 5.6 | 0.19 | 0.2 | [Waysons - Daydream / Progressive House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=ZynbJWCjJxg) |
| 1672 | 2015 | Dubstep | 青 | 64→74 | 16 | 0.94 | 0 | 5.6 | 0.21 | 0.2 | [Fytch - Blinded (feat. Kosta & Theo Hoarau) / Dubstep / NCS - Copyrigh](https://www.youtube.com/watch?v=-ygqbaRx3qo) |
| 1685 | 2015 | House | 黄 | 62→79 | 29 | 0.98 | 0 | 5.0 | 0.41 | 0.2 | [Distrion & Alex Skrindo - Entropy / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=iaKgF1Vf5bQ) |
| 1697 | 2015 | Indie Dance | 橙 | 61→73 | 20 | 0.98 | 0 | 5.6 | 0.25 | 0.2 | [Kontinuum - First Rain / Indie Dance / NCS - Copyright Free Music](https://www.youtube.com/watch?v=SKI1P2gEK54) |
| 1710 | 2015 | Trap | 緑 | 62→67 | 9 | 0.91 | -1 | 5.6 | 0.33 | 0.2 | [Umpire - Collins Ave. / Trap / NCS - Copyright Free Music](https://www.youtube.com/watch?v=1VgdNG3CI_E) |
| 1722 | 2015 | Tropical House | 黄 | 64→73 | 15 | 0.96 | 0 | 5.0 | 0.67 | 0.2 | [Diviners feat. Contacreast - Tropic Love / Tropical House / NCS - Copy](https://www.youtube.com/watch?v=u6RJv7f__Mg) |
| 1734 | 2015 | House | 黄 | 62→76 | 22 | 0.98 | 0 | 5.0 | 0.31 | 0.2 | [Lensko - Sarvagon 2015 / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=nnXvo3ouJjQ) |
| 1746 | 2014 | Bass House | 紫 | 62→74 | 19 | 0.97 | 0 | 5.6 | 0.15 | 0.2 | [Ash O'Connor & Curbi - Steeper / Bass House / NCS - Copyright Free Mus](https://www.youtube.com/watch?v=UhVbNDEDc1k) |
| 1758 | 2014 | House | 黄 | 61→71 | 16 | 0.98 | 0 | 5.0 | 0.55 | 0.2 | [Lensko - Circles / House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=ztvIhqVtrrw) |
| 1771 | 2014 | DnB | 紫 | 63→73 | 17 | 0.97 | 0 | 5.0 | 0.37 | 0.2 | [T & Sugah - Cast Away ft. Ayve / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=TUD8zrhU730) |
| 1782 | 2014 | Melodic Dubstep | 青 | 61→73 | 20 | 0.98 | 0 | 4.4 | 0.56 | 0.2 | [DM Galaxy - Paralyzed (Disfigure Remix) / Melodic Dubstep / NCS - Copy](https://www.youtube.com/watch?v=3gM612nH8Yo) |
| 1795 | 2014 | Melodic Dubstep | シアン | 63→75 | 20 | 0.98 | 0 | 5.6 | 0.39 | 0.2 | [Morley & Speo - Hope / Melodic Dubstep / NCS - Copyright Free Music](https://www.youtube.com/watch?v=AUEdtwct0ac) |
| 1807 | 2014 | DnB | 紫 | 64→75 | 16 | 0.96 | 0 | 5.6 | 0.17 | 0.2 | [Sub.Sound - Feel The Buzz / DnB / NCS - Copyright Free Music](https://www.youtube.com/watch?v=L-pqDqfQf1k) |
| 1819 | 2013 | Progressive House | 黄 | 64→73 | 14 | 0.95 | 0 | 5.6 | 0.21 | 0.2 | [Verm - Explode / Progressive House / NCS - Copyright Free Music](https://www.youtube.com/watch?v=vbXl-Ne-eMM) |