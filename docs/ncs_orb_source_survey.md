# NCS風ビジュアライザー（円形ORB）ソースコード／実装資料 調査

- 調査日: 2026-12-20
- 対象: NoCopyrightSounds (NCS) MVの円（Rusted layout）の制作手法・再現実装
- 前提（我々の実測、親タスクからの引き継ぎ）: 正円、中心 70.6%W・50%H、直径 無音59%H→大音量75%H、全帯域RMS相関0.963、attack約20ms／release約50ms、リングFWHM 5.6%Hで太さ不均一（次数4ローブ）、内側は回転球面でなく波打つドット格子の膜が円内を掃引、1曲1色、2023年から約3秒フェードイン。
- 方針: コード丸写しはしない。手法・パラメータの参考のみ。ライセンス不明のものは「参考のみ・転載不可前提」。

## 証拠区分の凡例

- **[実読]** = 本調査でページ本文を開いて確認したもの。
- **[検索のみ]** = 検索結果スニペットで確認したもの。本文未読のため、数値・主張は二次情報として扱う。
- **[推論]** = 上記＋我々の実測からの推論。出典の主張ではない。

---

## 結論（先に）

### 本家の制作手法として最も有力な説

**Adobe After Effects CS6 + Red Giant Trapcode Form（Trapcode Suite 11世代）で、Rusted MediaのDanielが作り、NCSのBilly Woodfordが2013年に使用権を購入した**、という説が圧倒的に有力。[実読: 出典1]

根拠:
1. NCS Wiki（Fandom）が「Rusted utilized the Trapcode plugin in After Effects」「original visualizer was created using Trapcode 11 and Adobe After Effects CS6」「visualizer template is available here（Driveリンク）」と具体的に記載。[実読]
2. 同Wikiが年次改変をプラグイン用語で説明している: 2014年に「disperse settingを除去（=0）」→粒子が線・格子状に整列し粒状感が減った／2014年末「glowing sphere」化／2015年モーションブラー／「Shadowlet」設定で右上・左下に黒い角／粒子タイプ Sphere（ほぼ透明）・Glow Sphere（中不透明）・Star DOF（完全不透明）の3系統。[実読] これらは全てTrapcode Formの実在パラメータ名（Disperse、Particle Type: Sphere/Glow Sphere/Star、等）と一致する。[実読: 出典3, 検索のみ: 出典4,5]
3. 再現実装2件（NCS4AU、NCS4JS）がいずれも「Trapcode Formの代替」として Perlinノイズ＋ドット格子＋球面投影／変位 で再現しており、Audio Spectrumバー方式ではない。[検索のみ/実読: 出典7,8]
4. 我々の実測「全帯域RMS相関0.963で直径が伸縮」「スペクトラムバーが見えない」は、FFTバーではなく FormのAudio Reactor／Sound Keys系の振幅で粒子球のサイズ・変位を駆動する方式と整合する。[推論]

対抗説の評価:
- **Audio Spectrum + Polar Coordinates**: 円形スペクトラムの定番チュートリアル手法だが[検索のみ: 出典11,12]、放射バーが主役になり本家の「ドット膜＋太いリング」とは質感が違う。Avee Player／EzVisualizer等の「NCS風」量産テンプレートはこの系統（120バー等）で、本家とは別物。[検索のみ: 出典13,14]
- **Plexus（Rowbyte）**: 点＋近接線ネットワーク。本家に線（エッジ）が見えないため不一致。NCS関連の言及も検索で見つからなかった。[検索のみ: 出典15]
- **Trapcode Particular**: エミッタから生まれて死ぬ粒子。本家は寿命のない固定格子（Formの定義そのもの[実読: 出典3]）の見え方で、Particular単独は不一致。ただし補助（背景粒子等）併用はあり得る。[推論]
- **CC Sphere / ZGameEditor / TouchDesigner / Blender**: 本家制作（2012–2013年、AE CS6時代）の言及は検索で確認できず。ZGameEditorはFL Studio同梱の汎用ビジュアライザで、NCS専用プリセットの存在は確認できなかった。[検索のみ: 出典16]

### ドット膜の正体への示唆

最有力: **Trapcode FormのBase Form（Sphere-Layered、またはBox-Gridを球面状に変形したもの）の粒子格子に、Fractal Field（4次元Perlinノイズ、時間軸=Evolution／Flowで掃引）をDisplaceとして適用したもの**。[推論、根拠は出典1,3,4,5]

- Formは「寿命のない格子状3D粒子系」で、Fractal Fieldが粒子を方向ごとにずらして有機的パターンを作り、時間で進化する。[実読: 出典3]
- Fractal Fieldは4次元Perlin（x,y,z,時間）で、Displace／Affect Size／Affect Opacity、Flow X/Y/Z、Flow Evolution、F Scale、Complexity、Fractal Sum（noise／abs(noise)）を持つ。[検索のみ: 出典4]
- 我々の「膜が円内を掃引する」は Flow X（ノイズ場が格子を横切って流れる）または Evolution進行で説明できる。「回転球面でない」点も、球が回るのではなくノイズ場が流れるFormと一致する。[推論]
- 「次数4ローブの太さ不均一」は、(a) Shadowlet（右上・左下の黒い角＝対角2方向の減衰）[実読: 出典1]、(b) Fractal Fieldのabs(noise)による稜線状変位、(c) Spherical Fieldのfeather、の複合で生じ得る。特に(a)は本家に実在した設定であり、対角方向の非対称を我々が次数4として検出した可能性がある。[推論]
- Base FormがSphere-LayeredかBox-Gridかは出典から確定できない。Sphere-Layeredなら同心球殻の粒子が前後2層に見え、中心部でドット密度が上がる。Box-Grid平面＋Spherical Fieldなら膜は1枚で掃引が明瞭。我々の「膜が掃引」観測は後者寄り、またはSphere-Layeredの前面殻のみが支配的に見えている状態と両立する。[推論] 再現2実装はどちらも「平面格子→球面投影／ノイズ変位」を採っており[出典7,8]、実務上はこの近似で十分近い。

### 我々の実装へ採用すべき手法・数値（提言）

1. **構造**: 平面ドット格子（目安: 一辺200–322点。Maxon公式クイックスタートはParticles X/Y=200[実読: 出典3]、NCS4JS既定dotCount=322[実読: 出典8]、NCS4AU分割数32–48推奨・最大64[検索のみ: 出典7]）→ 球面へ投影／円内クリップ → Perlin（fBm）変位。D3D11では頂点シェーダ／コンピュートで格子点位置を計算し、インスタンスド・クワッド（ソフト円スプライト）で描くのがNCS4JS方式（位置テクスチャ＋インスタンス＋分離ガウスぼかし＋合成[実読: 出典8]）と同型で移植しやすい。
2. **ノイズ**: 4次元Perlin（xyz＋時間）または3次元Perlin＋Flow方向スクロール。Displace量は直径の概ね10–20%から開始（Formの作例はDisplace=100に対しSize XYZ=300[実読: 出典3]、別作例もDisplace=100・F Scale=7・abs(noise)[検索のみ: 出典6]）。Fractal Sumはabs(noise)寄りで稜線感を出すか要実機比較。F Scaleは「円内に大きなうねりが2–4山」になる粗さから。
3. **音声駆動**: FFTバーは使わない。全帯域（または低域加重）RMS／振幅エンベロープ1本で (a) 直径 59%H→75%H、(b) ノイズ変位量、(c) ドット輝度／サイズ を同時駆動。NCS4AUは20–400Hz帯域・サイズ感度とノイズ感度を分離[検索のみ: 出典7]、NCS4JSは低域加重＋バネ・ダンパ[実読: 出典8]。我々の実測 attack20ms/release50ms を優先し、バネは入れても弱く（実測エンベロープを壊さない範囲）。
4. **Disperse=0**: ランダム散布を入れない。格子整列が本家の2014年以降の質感（線・格子状、粒状感なし）[実読: 出典1]。ドット位置ジッタは0か極小。
5. **粒子タイプ**: Glow Sphere相当＝中心が明るく縁が柔らかいソフトドット＋加算／スクリーン合成＋ガウスぼかし（ブルーム）1段。リングFWHM 5.6%Hはドット自体の大きさ＋ぼかし＋球殻の縁（リム）で密度が上がる投影効果の合成として作る。単なる円環描画にしない。
6. **Shadowlet相当**: 右上・左下方向に弱い減衰（対角グラデーション）を掛けると次数4ローブ／黒い角を再現できる可能性。強さは実測ローブ振幅に合わせて後付け調整。[推論]
7. **色**: 1曲1色（ジャンル色）。Wikiに年代別HEXとvibrance/saturation/hue調整値の記録あり（例: 2013赤 #FF4040、青 #2521FF、黄 #ECEC2F、シアン #27F1FF、ピンク #FF33FD。ただし「一部不正確・非公式の可能性」注記あり）[実読: 出典1]。色は白寄せ（whitened）＋グローで飽和する作り。
8. **モーションブラー**: 2015年以降本家はモーションブラー有効（29.97fps素材）[実読: 出典1]。リアルタイムでは前フレーム残像（フィードバック減衰）で近似すると膜の掃引が滑らかになる。
9. **フェードイン約3秒**（2023年以降、我々の実測）は演出として維持。Wikiの2023年記録（ロゴのwrite-in廃止→fade-in化、Arcade円アニメ簡略化）[実読: 出典1]と時期が合う。

---

## 出典一覧

### 1. NCS visualizer | NoCopyrightSounds Wiki (Fandom) [実読・全文]
- URL: https://nocopyrightsounds.fandom.com/wiki/NCS_visualizer
- 分かったこと: Rusted MediaのDanielがTrapcode（AE）で作成、2013年初頭から使用、右側に円・左にロゴ。2014年disperse除去で粒子が線・格子状に。2014年末glowing sphere化・太く。2015年モーションブラー（29.97fps）、Shadowlet（右上・左下の黒い角）、粒子タイプSphere/Glow Sphere/Star DOF。2022年グロー不透明度低下・半径増。2024年NCS13モーションブラー円、Geometry Dash四角版（nasgubb）。Arcade版は音量で粒子が右へ移動、2023年円アニメ簡略化・ロゴfade-in化。原典はTrapcode 11＋AE CS6、テンプレートへのDriveリンクあり（本調査では未取得・未使用）。年代別色HEX多数（非公式注記あり）。
- 手法／パラメータ: Trapcode Form系。disperse=0、sphere feather 0・opacity 30–50等の断片的数値。
- ライセンス: Fandom Wiki本文はCC BY-SA系（ページ自体のライセンス表記は本調査で未確認）。テンプレートファイルは権利者不明のため転載・流用不可前提。
- 注意: 検索スニペットと本文で「他バージョンで再現可否」の記述が食い違う箇所があった（Wikiは随時編集される）。数値は参考値。

### 2. NoCopyrightSounds | NoCopyrightSounds Wiki (Fandom) [検索のみ]
- URL: https://nocopyrightsounds.fandom.com/wiki/NoCopyrightSounds
- 分かったこと: 2013-02-13「A Single Step」からRustedの円、2014-02-20 disperse=0（初出「Steps」）、2014-11-19 Alan Walker「Fade」で現代版。ジャンル色一覧。
- ライセンス: 同上。

### 3. Maxon公式 Trapcode Form「What is Form?」 [実読]
- URL: https://help.maxon.net/rg/en-us/Content/html/03-Form-what-is-form.html
- 分かったこと: Formは寿命のない格子状3D粒子系。Base Formが粒子配置を決める。クイックスタート数値: Size XYZ=300、Fractal Field Displace=100、Particles X/Y=200でメッシュ状に。Fractal Fieldは時間で進化。
- ライセンス: Maxon公式ドキュメント。引用・参考のみ。

### 4. Maxon公式 Form UI概要／Fractal Fieldグループ [検索のみ]
- URL: https://help.maxon.net/rg/en-us/Content/html/04-Form-summary-of-ui.html
- URL: https://help.maxon.net/rg/en-us/Content/html/31-Form-fractal-field.html
- 分かったこと: パラメータ群はBase Form／Particle（Glow含む）／Layer Maps／Audio React／Disperse and Twist／Fractal Field／Spherical Field／Kaleidospace。Fractal Fieldは4次元Perlin、Displace・Affect Size/Opacity・Flow X/Y/Z・Flow Evolution・F Scale・Complexity・Fractal Sum（noise/abs(noise)）。Audio ReactorはDisplace X/Y/Z等に連動。
- ライセンス: 同上。

### 5. Trapcode Form作例・解説（CGらぼ／Little Men／Creative Bloq／CG Channel） [検索のみ]
- URL: https://foreverlab.hatenablog.com/entry/2015/03/01/192720
- URL: http://www.little-men.com/Form_Tutorial.pdf
- URL: https://www.creativebloq.com/after-effects/experiment-particle-effects-9118568
- URL: https://www.cgchannel.com/2011/08/red-giant-releases-trapcode-suite-11-for-after-effects/
- 分かったこと: Base Form種別はBox-Grid／Box-Strings／Sphere-Layered／OBJ。Spherical Fieldは球状範囲だけ粒子を拡散（Strength/Radius/Feather）。Trapcode Suite 11（Form 2.0）はAudio Reactor（motion/dispersion/size/twistを周波数で駆動）、Layer Map、球面フィールド楕円化を搭載。作例数値: Displace=100、Flow X=100、Flow Evolution約2、abs(noise)、F Scale=7、Spherical Field Strength=77・Radius=200・Feather=100（海の生物作例でありNCS設定ではない）。
- ライセンス: 各記事・PDFは著作物。手法参考のみ。

### 6. AEチュートリアル「Liquid Sphere With Form」等 [検索のみ]
- URL: https://cgi.tutsplus.com/creating-an-audio-visualization-liquid-sphere-with-form--ae-16094t
- 分かったこと: Trapcode Formで有機的な液体球を音声反応させる定番チュートリアルが存在（Particular/Shine併用）。NCS専用ではないが「Formで球＋音声」の系譜の証拠。
- ライセンス: 有料／著作物。参考のみ。

### 7. potistudio/NCS4AU（AviUtl用NCS風ビジュアライザ） [検索のみ（DeepWiki経由）]
- URL: https://deepwiki.com/potistudio/NCS4AU
- URL: https://deepwiki.com/potistudio/NCS4AU/2-user-guide
- URL: https://deepwiki.com/potistudio/NCS4AU/2.2-audio-synchronization
- URL: https://deepwiki.com/potistudio/NCS4AU/3.5-spherical-projection-system
- URL: https://github.com/potistudio （プロフィール。リポジトリ本体は検索結果経由で存在確認、本文未読）
- 分かったこと: AviUtlカスタムオブジェクト（Lua/GLSL）。3D Perlinノイズ＋球面投影で点メッシュ生成。「Trapcode Formのサブセット再現」と明記。音声は20–400Hz、FFT4096、audioOffset 4フレーム・窓9フレーム平滑。半径＝基準＋音声強度×サイズ感度、ノイズ振幅も音声で増。推奨値: 球サイズ200–400（Classic例300）、分割数32–48（最大64）、点サイズ2–4、周期20–30、高さ50–100、球変換強さ0.8–1.0、EDM向けサイズ感度1.5–3.0／ノイズ感度2.0–4.0（README由来とされる値）。
- ライセンス: **未確認**。GitHub API検索スニペットではlicense=null。無断転載不可前提、手法・数値の参考のみ。

### 8. androidprod/NCS4JS（WebGL2 NCS風ビジュアライザ） [実読（GitHub README）]
- URL: https://github.com/androidprod/NCS4JS
- 分かったこと: 単一ESモジュール、依存なし。構成は (1) フラグメントシェーダでPerlinフラクタルノイズによるドット位置をdotCount×dotCount浮動小数テクスチャへ、(2) インスタンスド・クワッドでドット描画（中心距離で輝度減衰）、(3) 分離ガウスぼかし、(4) 元＋ぼかしを色で合成。低域加重解析＋バネ・ダンパ。既定dotCount=322（総数=322²）、既定色[1,0.4,0]、内蔵パレット黄/緑/赤/白/紫。デモモード（合成バス信号）あり。
- ライセンス: **MIT**（リポジトリ表示で確認）。ただし本調査ではコードを写さず構成のみ参考。

### 9. VideoHive Trapcode Form球ビジュアライザ・テンプレート [検索のみ]
- URL: https://videohive.net/item/audio-react-music-visualizer/22057731
- URL: https://videohive.net/item/audio-spectrum-music-visualizer/18738902
- 分かったこと: 「Magical Sphere」系テンプレートはTrapcode Form V3必須、orb distortion/rotation/wiggle調整可。市場でも球ORB＝Formが定番。
- ライセンス: 有料テンプレート。参考のみ。

### 10. B&H Trapcode Form 2製品説明 [検索のみ]
- URL: https://www.bhphotovideo.com/c/product/963274-REG/red_giant_tcd_form_v_trapcode_form_v_download.html
- 分かったこと: Layer MapはSphere Layered／OBJに適用可、Audio Reactorでmotion/dispersion/size/twistを周波数連動。
- ライセンス: 製品説明。参考のみ。

### 11. Audio Spectrum + Polar Coordinates作例（AEJuice等） [検索のみ]
- URL: https://aejuice.com/blog/how-to-add-a-picture-with-audio-spectrum-in-after-effects/
- URL: https://aejuice.com/blog/how-to-add-audio-spectrum-in-after-effects/
- URL: https://borisfx.com/blog/how-to-make-an-audio-visualizer-in-after-effects-1/
- 分かったこと: 直線スペクトラム（例: Frequency Bands=500、Maximum Height=1250、Thickness=7、Audio Offset=-20）をPolar Coordinates Rect→Polar 100%で円化、Mirror、Convert Audio to Keyframesでスケール連動。これが量産「円形スペクトラム」の正体で、本家のドット膜とは別系統。
- ライセンス: 各記事著作物。参考のみ。

### 12. Plexus解説 [検索のみ]
- URL: https://blinklabs.app/journal/plexus-effect-tech-lines-over-footage
- 分かったこと: Plexusは近接点同士を線・面で結ぶネットワーク。本家に線が見えないため不一致。NCSとの関連言及なし。
- ライセンス: 参考のみ。

### 13. EzVisualizer「NCS Visualizer」 [検索のみ]
- URL: https://ezvisualizer.com/ncs-visualizer
- 分かったこと: ブラウザ製NCS風。120バー円形スペクトラム（左右ミラー、低音が上・高音が下で合流、緩やかに回転）、キックで粒子バースト＋画面シェイク。NCS非公式を明記。本家手法の証拠にはならないが「バー方式クローン」の代表例。
- ライセンス: 商用サービス。参考のみ。

### 14. Avee Player／Velosofy NCS風テンプレート [検索のみ]
- URL: https://www.velosofy.com/blog/phonk-and-ncs-visualizer-guide
- URL: https://www.velosofy.com/blog/best-avee-player-templates-phonk-bass-trap
- 分かったこと: Avee（Android）用.vizテンプレート群。NCS風＝1色・滑らかな円スペクトラム・ぼかし背景・柔らかい粒子。やはりバー方式。
- ライセンス: テンプレート各作者。参考のみ。

### 15. ZGameEditor Visualizer（FL Studio） [検索のみ]
- URL: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual-de/html/effects_plugins.htm
- URL: https://www.makemusic.video/fl-studio-visualizer
- 分かったこと: FL Studio同梱の汎用リアルタイム3Dビジュアライザ（最大100レイヤー、粒子/トンネル/地形/テキスト）。NCS専用プリセット・本家使用の言及は確認できず。
- ライセンス: Image-Line製品。参考のみ。

### 16. TouchDesigner／Blender／p5.js／three.js系 [検索のみ]
- URL: https://alexcodesart.com/drawing-noisy-circles-with-p5-js-a-deep-dive-into-polar-coordinates-and-perlin-noise/
- 分かったこと: NCS再現を名乗るTouchDesigner/Blender実装は検索で確認できず（一般的な点群・粒子作例のみ）。p5.jsのPerlin円作例は手法参考程度。three.js系もNCS円の直接クローンは確認できず（NCS APIを使う別物等）。
- ライセンス: 各作例による。

### 17. NamuWiki NoCopyrightSounds [検索のみ]
- URL: https://en.namu.wiki/w/NoCopyrightSounds
- 分かったこと: RustedMedia（ノルウェー）のスペクトラムを2013年にBillyが許可を得て採用、2014年2月に微変更、2014年11月に透明度調整・円をふっくら・動きを分かりやすく、という経緯がWikiと一致。
- ライセンス: Wiki。参考のみ。

### 18. GitHub topic: nocopyrightsounds [検索のみ]
- URL: https://github.com/topics/nocopyrightsounds
- 分かったこと: topic配下はダウンローダ等2件のみで、ビジュアライザ・クローンは無し。GitHub上の直接クローンは本調査ではNCS4JS／NCS4AUの2件が実質全て。
- ライセンス: ―

---

## 未確認・限界

- 本家テンプレート（WikiのDriveリンク）は取得していない。Base Form種別（Sphere-Layered／Box-Grid）、Particles数、Audio Reactorの帯域・感度、F Scale等の実数値は未確定。
- Reddit等のフォーラム議論は検索で有意なものを確認できなかった（検索結果はWiki・再現実装・量産テンプレートに集約）。
- YouTubeチュートリアル動画そのもの（「pixel perfect NCS visuals」系）は要約ページ経由の検索確認のみで、動画本文は未視聴。Saber＋「Circle Visualizerプラグイン」を使う量産再現の存在だけ記録する: https://gist.ly/youtube-summarizer/how-to-make-pixel-perfect-ncs-visuals-in-after-effects [検索のみ]
- NCS4AUのライセンスは未確認のため、コード・数値の丸写しはしないこと。NCS4JSはMITだが、本提言は構成の参考に留めた。
