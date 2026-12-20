# 研究メモ：世界のEDM／ハードコア系ライヴ演出 → プロジェクターレーザーへの翻訳

調査日: 2026-12-19
対象: Defqon.1（Endshow / Power Hour）、Qlimax（アンセムショー／ステージリビール）、
Dominator、Reverze、Masters of Hardcore、Thunderdome、Decibel、Intents、Supremacy、
Ultra Miami（メインステージ／RESISTANCE）、Tomorrowland、EDC Las Vegas、VELD、
Creamfields（Steel Yard）、Awakenings、Time Warp、レーザー／照明オペレーター実務
（Pangolin BEYOND バスキング、grandMA キュースタック、Depence プリビズ、
タイムコード運用）、ハードスタイル／ガバー／ビッグルーム／テクノの楽曲構造と音響解析。

## 統合サマリ（2026-12-20 3000曲実音声解析・v13）

- **査定表: 120ジャンル・3071行**（既存1271 + 拡張1800。各ジャンル平均25曲）。
  国別（主アーティスト国）: UK 625 / US 573 / NL 471 / FR 265 / DE 204 / RU 163 /
  IT 124 / AU 96 / JP 87 / BE 83 / SE 82 / CA 58 ほか。
- **実音声解析: ユニーク3084曲**（詳細は13章）。メタデータ査定のみではない。
- 以下はv12時点のサマリ（1271曲）。

## 統合サマリ（2026-12-19 研究6班統合・v12）

- **総査定曲数: 1271曲**（実数カウント: research_parts 全6ファイルの査定表データ行を
  機械集計。part1 204 + part2 200 + part3 240 + part4 227 + part5 200 + part6 200 = 1271。
  ヘッダ行・区切り行・集計見出しは除外。1200曲以上を確認）
- **ジャンル数: 120ジャンル**（各part 20ジャンル×6。集計・メモ等の非ジャンル見出し7件は除外）
- **国別集計**（主アーティスト国で1曲1票、合計1271）: US 245 / UK 240 / NL 222 / FR 126 /
  RU 81 / DE 74 / IT 52 / JP 32 / AU 29 / SE 29 / BE 28 / CA 25 / DK 13 / IL 12 / NO 8 /
  ES 8 / ZA 6 / MX 6 / MK 5 / その他 18（BR・CH・AR各3、AT・PT・PL・NZ・IE各2、
  XK・JM・NG・ML・KR・CL・EG・UA・FI・EE・VE各1）。
  共演国も数える延べ集計では合計1331票で US 255 / UK 247 / NL 233 / FR 131 / RU 83。
- 推定器は従来の19クラス＋ZAAG属性を維持し、120ジャンルを集約（対応表は12.3節）。
  クラス追加・統合は行っていない（GUI表示・演出パラメータの互換維持のため）。
- 学習反映と検証は12章。査定表全文は付録B〜G（research_parts の複製、原本も同梱）。

### 目次

1. 大原則：対比と温存 ／ 2. キューのタイミング ／ 3. 色の使い方 ／
4. パターン語彙 ／ 5. フェス別メモ ／ 6. ジャンル別楽曲構造 ／
7. 実装可能な演出ルール表 ／ 8. 研究→実装 対応表 ／ 9. 限界と未確認 ／
10. 追加調査の統合 ／ v7追記 ／ 11. 一晩研究（367曲・19クラス化） ／
12. 研究6班統合・1271曲学習（v12） ／ 付録A 一晩研究査定 ／
付録B〜G 研究6班査定表全文（120ジャンル・1271曲）

---

## 表記ルール

- 出典で確認できた内容。URLを併記する。
- 写真・映像説明から読み取った視覚的傾向。制作側の公式仕様ではない。
- 事実・観察を、プロジェクター1画面・レーザー＋フラッシュのみの
本アプリ用に数値化した提案。実フェスの数値そのものではない。
- ルール番号 R1〜R20 が実装との対応キー。末尾の対応表で
「どの知見がどのコード／パラメータになったか」を1対1で示す。

---

## 1. 大原則：対比と温存が「安っぽさ」を消す

### 1.1 レーザーは「調味料」――大きな瞬間に温存する

- VELD Music Festival 2026 のレーザー担当 DC Lasers（Pangolin BEYOND
Advanced、12台の40Wプロジェクター、タイムコードなしの完全バスキング）は
「バスキングではレーザーを大きな瞬間のために温存したい。レーザーは調味料で、
主菜は照明と映像」と述べ、コーラス前半だけレーザーを出し後半は照明・映像に
譲る運用をしている。対比を作り、各要素に輝く時間を与えるためである。
https://Pangolin.com/blogs/news/veld-festival-2026
- Defqon.1 Endshow のクリエイティブリード Jonas Schmidt は各シーンを
「ダンス」と表現し、観客の期待に応える場面と、あえて逆をやって対比を作る
場面を使い分ける。突然の暗転や静かな passage はミスではなく設計である。
https://www.hardcultr.com/culture/defqon-1-endshow-how-it-is-built/
- Decibel Outdoor は日没後22:00からの「Dark Hours」に光・レーザー・炎を
一気に引き上げて1日のピークを作る。特別なショー要素はエンドショーのために
温存される、と主催側が明言している。
https://www.decibeloutdoor.com/the-mainstage
https://hardnews.nl/en/b2s-about-the-decibel-2019-mainstage-live-loud-this-is-the-beginning-of-a-new-legacy/
- 本アプリには照明・映像部門がないので「譲る相手」は暗転と
フラッシュである。常時最大出力は対比を殺し安っぽくなる。セクションごとに
「リグの何割を解放するか」（reserve）を決め、ドロップでのみ全解放する。→ R1

### 1.2 暗転・静寂は演出の一部

- Qlimax 2019 では開演の儀式で「静かになり、暗くなって」から幕が落ち、
雷・花火・煙とともにステージが現れた。幕でステージを隠すこと自体が緊張を
高めるショー要素とされている。
https://www.hardstylereport.com/en/reports/qlimax-2019-symphony-of-shadows/
- Supremacy 2019 のアンセムメーカー発表でも、暗く静かな状態がしばらく
続いて観客がそわそわしたところでアナウンス→花火とレーザーが一斉に来た。
https://www.hardstylereport.com/en/reports/supremacy-2019/
- EDMのドロップ直前には1拍〜1小節の無音（ミュートギャップ）が置かれる
ことが多く、その静寂が緊張を保持したままダウンビートの再投入を大きくする。
https://armonai.app/en/lessons/arranging-an-edm-track
https://www.mixplained.com/episodes/14-anatomy-of-a-drop/
- ドロップ直前の隙間を検知したら、ビームをフリーズ＋ほぼ暗転
させ、ダウンビートで全解放する。隙間が長いほど解放は大きく見える。→ R6

### 1.3 長い時間軸のアークと「リセット」

- Defqon.1 2026 の照明デザイナー Robbert-Jan Vernooij は、エンドショー
終盤に観客の上にビームのグリッド＝「光の屋根」を作って空間を閉じ、小さく
親密な世界に落としてから、ゆっくり消してステージ全体を再び開く「メンタル
リセット」を設計した。大きな瞬間を重ねた後に一度落とすことが次を大きくする。
https://www.syncronorm.com/newsitem/defqon-2026
- Qlimax の一夜はアーリーハードスタイルで開き、重いハードコアで終わる
ように、ジャンルの幅そのものが夜のアークになっていた。
https://www.edgepedia.org/qlimax
- Power Hour はエンドショーの概念を昼間に翻訳し1時間に拡張したもので、
60分に93曲、スタイルとアーティストを高速で旅する。昼間はレーザーが映えない
ため他のショー要素が担う、という割り切りが前提にある。
https://hardnews.nl/en/an-interview-with-the-team-behind-power-hour-we-still-have-lots-of-tricks-up-our-sleeve/
- ブレイクではシート／グリッド系の「屋根」を薄く出し、ドロップで
空間を開く。セクション推定がそのままアークになる。→ R11, R17

---

## 2. キューのタイミング：小節・フレーズ・フィル・隙間

### 2.1 タイムコード勢とバスキング勢、どちらも「拍」に着地する

- Defqon.1 の全ステージのショーはタイムコード駆動で、Depence で
事前に組み立てられる。事前プログラミング約1か月、現地約3時間、レーザー・
SFX・パイロが同一ファイル内。REDステージだけで約34,000のタイムコード
イベントがある年もあった。
https://www.hardcultr.com/culture/defqon-1-endshow-how-it-is-built/
https://www.syncronorm.com/newsitem/defqon-2026
- Masters of Hardcore ではアーティスト紹介イントロがタイムコードで
ミリ秒単位に同期され、「フレームXからYまでこの形・この色のレーザー」という
脚本が各部門に渡る。ライブ部分はより自由なバスキングである。
https://plsn.com/articles/festival-spotlight/lasers-intensify-masters-of-hardcore-visuals/
- EDC Las Vegas 2014 の kineticFIELD では30台以上のレーザーが
タイムコード同期とライブ操作の両方に対応し、DJイントロ9本（計60分）の
タイムコードショーが組まれた。
https://plsn.com/newsroom/all-news/main-stage-laser-effects-at-edc-las-vegas-2014-provided-by-lasertainment/
- Reverze では照明を「器具の種類」ではなく「色のバンプ・ルック・動きの
組み合わせ」で分割し、2人のオペレーターが同時操作して素早いルック切替と
アクセントを出す。ショーは Depence2 で10日間事前プログラミングされた。
https://plsn.com/featured/leon-driessen-and-ld-company-power-big-looks-at-reverze-with-chamsys-magicq-mq500m/
- VELD のバスキングではキューの大半が固定秒数ではなく「音楽の拍」
基準でプログラムされていた。
https://Pangolin.com/blogs/news/veld-festival-2026
- 本アプリはタイムコードを持てないので、ビート格子へのPLL吸着と
小節頭でのパターン／色切替で「着地」を再現する。秒数ではなく拍・小節で
すべてのキューを数える。→ R2, R18

### 2.2 チェイス（横断）とバウンス

- VELD ではプロジェクター間にキューのオフセットを入れることで、単一の
レーザー効果が一斉発火ではなくステージを横断して移動するようにした。
またY軸を使った「バウンス」動作でエネルギーと奥行きを足していた。
https://Pangolin.com/blogs/news/veld-festival-2026
- grandMA のバスキング実務では、ディマー／カラー用とムーブ用の
スピードマスターを分け、グループマスターで器具群ごとの強度を握る。
強度・速度・色・フラッシュは独立した軸として操作される。
https://www.controlbooth.com/threads/busking-ideas-for-grandma.37379/
https://www.controlbooth.com/threads/good-busking-setup-on-grandma2.43212/
- エミッタ列に位相オフセットのある強度チェイスを走らせ、
アクセントに着地させる。行全体のYバウンスはパルスに同期させる。
チェイス量とバウンス量はセクションとジャンルで変える。→ R3, R4

### 2.3 フレーズ構造（8/16/32小節）

- EDMは8小節フレーズ単位、セクションは16・32小節の倍数が基本。
Intro 16–32、Breakdown 16–32、Build 8–16、Drop 16–32。128BPMでは
1小節=1.875秒、8小節≈15秒。
https://armonai.app/en/lessons/arranging-an-edm-track
- ハードスタイルの典型構成例：Intro16／Kick section16／
Breakdown32（キックなし）／Build16／Drop32／Breakdown16／
Anti-climax16／Outro16。150BPMで32小節は51秒。
https://exnilo.co.uk/tools/arrangement-generator/hardstyle/
https://armonai.app/en/genres/hardstyle
- ビルドの道具立て：スネアロール（4分→8分→16分→32分と倍速化、
音量・ピッチ上昇）、ライザー（ノイズの上昇フィルター／12–24半音の
ピッチ上昇）、マスターのハイパスで低域の重さを奪う、ドロップ前
1拍〜1小節の無音。
https://armonai.app/en/lessons/arranging-an-edm-track
https://sounds.f8ware.com/mp_transitions.html
- ビルドは連続量ではなく「段階」で追加する。4段階に量子化し、
段階ごとに点灯本数・チェイス・フラッシュを一段上げる。フィル（小節末の
ロール加速）では角度・密度だけを速くし、全画面点滅はしない。→ R5, R15

### 2.4 フェイクドロップへの警戒

- ロー／エクストラローハードスタイルでは4小節のフェイクドロップ、
16分・三連符キックロール、1曲で4–6種のキック使い分けが特徴とされる。
https://sonaa.ca/en/styles/hardcore/rawstyle/
https://www.edgepedia.org/rawstyle
- ドロップ確定にはクールダウン（原則32ビート、静寂・ビルドを
挟んだ本物は16ビート後から）とヒステリシスを置き、同じドロップで
二重発火しない。→ R20

---

## 3. 色の使い方：単色支配と2色ルール

### 3.1 70 / 25 / 5 の視覚予算

- 舞台照明の色設計では「2-Color Rule」として、1曲・1シーンの色を
対照的な2色＋中立の白に制限し、配分を支配色約70%／対照アクセント約25%／
句読点としての白約5%にする指針がある。50/50に割ると凡庸で安っぽくなる。
白はブラインダー・ストロボ・要所のキーに温存する。
https://unilighter.cc/info/course/module-02/lesson-04
- 補色ペアは最も強い対比を作るが、完全に均等な50/50分割は毒々しく
見えるため一方に重みを寄せる。類似色は穏やかで統一感、三色は1色が支配
しないと忙しくなる。彩度の高い色を同時に多く使うと騒がしく安っぽい。
https://www.c-lighting.com/info/how-to-choose-stage-lighting-fixtures-dmx-103555706.html
https://droplit.show/help/licht-wissen/farben-die-zusammenpassen.html
- 「色が多すぎる／ランダム」ことが安っぽさの主因で、2色に絞って
次の曲の部分で替えるのが定石、という実務ガイドもある。テクノは単色
（冷たい白か赤）と大量の暗闇が典型とされる。
https://droplit.show/help/licht-wissen/farben-die-zusammenpassen.html
- Ultra RESISTANCE Megastructure の写真は圧倒的に飽和した赤一色の
レーザーフィールド＋幾何学的な交差、時折の黄・白アクセント。Creamfields
Steel Yard は濃い緑のレーザーグリッド／ファンが支配的。Supremacy は
青・緑のレーザーの網、後に青ビーム＋赤いステージサイン。Thunderdome は
青・白の交差、飽和した赤ウォッシュへの切替など、セクションごとに
単色フィールドが入れ替わる。均等に混ざった虹色はほぼ見られない。
https://www.instagram.com/p/Dg314yiiHpO/
https://www.instagram.com/reel/Dg1B9OYP21e/
- ビーム色配分を現行の主色／副色50/50から
支配70%／アクセント25%／白5%（ドロップ・フィナーレのみ白あり）に変更。
ジャンルで支配率を変える（テクノ85%、ガバー80%）。→ R8, R19

### 3.2 2色スワップ・キュー

- grandMA バスキングの定番に「2-color cue list」がある。1つ目の
キューでスポット／ビームが白・ウォッシュが赤、2つ目のキューで役割を
入れ替える。GOボタンで進める2キュー構成で、リグ全体の色スキームを
一瞬で反転できる。赤／白、青／黄、シアン／マゼンタ等が定番ペア。
https://www.controlbooth.com/threads/busking-ideas-for-grandma.37379/
- フェスティバル用バスキングレイアウトでは、グループ別強度フェーダー、
強度／位置／FXのスピードマスター、位置ボタン、全リグ色、グループ別
フラッシュ、2色スタック、器具ストロボと実ストロボが並ぶ。
https://www.controlbooth.com/threads/good-busking-setup-on-grandma2.43212/
- 支配色とアクセント色の役割を小節／フレーズ境界で入れ替える
「スワップ」を実装する。スワップ周期はジャンル別（ガバー4拍、ハード
スタイル／ビッグルーム16拍、テクノ32拍）。ドロップ呼吸の後半（3–4小節目）
でもスワップし、引く代わりに色で変化を付ける。→ R7, R9

### 3.3 パレット切替のタイミング

- 色は曲の部分ごとに割り当てるのが定石（ヴァース1色、コーラス第2色、
ピーク第3色）。新しい色はコーラス頭で「1色だけ」足すと効き、6色を6色に
替えても誰も気付かない。
https://droplit.show/help/licht-wissen/farben-die-zusammenpassen.html
- Qlimax のステージリビールでは、カーテンにレーザーでロゴと文字を
投影し、圧倒的なイントロの後に幕が開いてLEDに囲まれたステージが現れた。
アンセムショーはレーザーと炎、観客の合唱を伴う夜の中心儀式だった。
https://hardnews.nl/en/25810/
https://www.festivalling.com/reports/qlimax-the-source-code-of-creation-report/
- パレット自動切替は「16拍ごと機械的に」ではなく、
ドロップ発火時と、ドロップ外のフレーズ境界に限定する。ドロップの最中に
色世界が替わると解放の集中が散る。→ R10

### 3.4 アーティスト／イベントカラー

- UMFグリーン、Defqonレッド／ゴールドのようなイベント固有色が
支配色として機能し、対照色はアクセントに留まる。本アプリの既存5パレット
（UMFグリーン、Defqonレッド、マゼンタ／シアン、アイス、サンセット）は
この構造に合っているので維持し、配分と切替タイミングだけを直す。→ R8

---

## 4. パターン語彙と使い所

- レーザーの古典的効果はファン（左右スイープの扇）、シート／
リキッドスカイ（観客上の波打つ天井）、トンネル（円を描く光の円錐）、
グラフィックス（壁面の図形・ロゴ）。ヘイズがあって初めてビームが
空中で見える。
https://www.moshwash.in/blog/rave-laser-show/
https://www.uking-online.com/blogs/stage-lighting-dmx-knowledge-hub/how-to-create-a-laser-light-show
- Pangolin BEYOND のライブ制御はキュープレイヤーと Live Control
（位置・回転・サイズ・色・明るさ・速度）で構成され、キューの中身と
全体変調が分離している。
https://wiki.pangolin.com/doku.php?id=beyond:livecontrol
- Creamfields Steel Yard では112台のレーザーをAフレームに並べて
アーティストロゴのシルエットを作り、幾何学そのものが署名になった。
対称・平行・格子のような「読める幾何」が高級感の源である。
http://www.lightingandsoundamerica.com/news/story.asp?ID=-720CJS
https://plsn.com/newsroom/international-news/story-8/
- Awakenings は抽象的な美学で、物語を語るのではなく音楽体験を
増幅する方向。360°グリーンレーザー、上下する中央オブジェクト、
セットごとに進化する動的構造などが使われる。
https://www.edgepedia.org/awakenings-festival
https://www.instagram.com/p/DRWwTA3jRVj/
- Time Warp はフロア全体を光で包む設計で、レーザーはビルドの
ピークで爆発的に入る。ストロボ多めの高速キューをパーカッシブな
リズムに同期させる言語が特徴とされる。
https://djmag.com/content/time-and-time-again
https://thelatoday.com/time-warp-la-global-techno-titan-makes-west-coast-debut/
- 既存18パターンをセクション別プールで使い分ける現行方式を
維持し、ジャンルでプールを寄せる：
- BREAK: シート／カーテン／グリッド（屋根・リセット）→ R17
- BUILD: 収束・ピンポン・波（狭まる／速まる）
- DROP: スターバースト／クロス／X（爆散・交差）
- GROOVE: ファン開閉／サーチライト（呼吸・横断）
- ANTI: ファン開き／スパイラル（スクリーチ連動）
- テクノ寄り: シート／グリッド／カーテン比重増、切替を遅く
- ガバー寄り: クロス／X／スターバースト／サーチライト比重増
- ビッグルーム寄り: 収束／スターバースト／ファン（大振りで単純）
→ R11, R14

---

## 5. フェス別メモ（翻訳に効く部分だけ）

- Defqon.1 Endshow: 固定長・タイムコード・フレーム単位。対比の設計、
暗転は意図。Power Hour はその昼版で高速なスタイル横断。
https://www.hardcultr.com/culture/defqon-1-endshow-how-it-is-built/
- Qlimax: 幕リビールとアンセムショーが儀式の中心。照明3卓＋認定レーザー
オペレーター。夜のアークはアーリー→ハードコア。
https://en.wikipedia.org/wiki/Qlimax
- Dominator: エンドショーが看板。白・マゼンタのレーザーが高速な歪みキックに
同期し、花火で締める。色フィールドはセクションで入れ替わる。
https://www.instagram.com/reel/Da8sujgoy4m/
- Reverze: ルック＝色バンプ＋動きの組み合わせ。2オペ同時操作、Depence事前
プログラミング、アンセム伝統。
https://plsn.com/featured/leon-driessen-and-ld-company-power-big-looks-at-reverze-with-chamsys-magicq-mq500m/
- Masters of Hardcore: イントロはタイムコードでミリ秒同期、ライブは自由。
「ハードコアは巨大なので巨大な効果が要る。レーザーは特別な瞬間を際立たせる」
（Laserfabrik）。
https://plsn.com/articles/festival-spotlight/lasers-intensify-masters-of-hardcore-visuals/
- Thunderdome: 青・白交差と赤ウォッシュの単色フィールド切替、ストロボ同期。
https://www.instagram.com/p/Dg314yiiHpO/
- Decibel: Dark Hours（22:00〜）に一気にピーク。レーザーは「微妙な瞬間から
強力なドロップまで」精密にプログラムされる。
https://www.decibeloutdoor.com/the-mainstage
- Intents: クロージングは深い紫ウォッシュから緑・白レーザーの空スイープへ。
https://www.facebook.com/reel/2328205757742853/
- Supremacy: アンセム発表前の暗転・静寂→一斉点火。ロー中心の単一ステージ。
https://www.hardstylereport.com/en/reports/supremacy-2019/
- Ultra Miami: メインは巨大LED＋同期レーザー＋パイロ。RESISTANCE は
工業的・催眠的で、レーザーはドロップを高めるが音楽の邪魔をしない。
https://edmmaniac.com/festival-report-card-ultra-miami-2026/
https://voluxlighting.com/news/production-insights/resistance-ultra-2025/
- Tomorrowland: メインステージは世界観そのもの。56台のレーザー、公演ごとの
イントロショー、音楽・照明・映像・特効のリアルタイム同期技術。
https://press.belgium.tomorrowland.com/tomorrowland-unveils-consciencia-a-mainstage-built-around-the-world-of-emotions
- EDC Las Vegas: kineticFIELD のタイムコード精度とヘイズによる体積感。
https://plsn.com/newsroom/all-news/main-stage-laser-effects-at-edc-las-vegas-2014-provided-by-lasertainment/
- VELD: 完全バスキングの温存哲学、拍基準キュー、チェイス横断、Yバウンス。
https://Pangolin.com/blogs/news/veld-festival-2026
- Creamfields Steel Yard: 幾何学シルエット（ロゴ型レーザー配列）、
BEYONDサーバーモードで照明とレーザーの同時制御。
https://www.tpimagazine.com/calvin-harris-at-creamfields-2016/
- Awakenings / Time Warp: 抽象・催眠・単色支配、緩やかな変化と
ピークでの高速ストロボキュー。
https://www.edgepedia.org/awakenings-festival
https://www.designboom.com/design/ice-caves-plant-cells-hexagons-stage-designs-time-warp-techno-music-festival-interview-07-06-2025/

---

## 6. ジャンル別楽曲構造と音響的署名

### 6.1 ハードスタイル（約150BPM）

- 基本150BPM（初期140–145、現代は155付近まで）。キックは tok
（30–60msのクリック）と、ピッチが下がって主音に落ち着く飽和した tail
（200–300ms）の二部構成。tail基音はF〜A、約43–55Hz。
https://sonaa.ca/en/styles/hardcore/hardstyle/
https://armonai.app/en/genres/hardstyle
- リバースベースはキック間の裏拍で膨らむ低音（ローパス200–400Hz）。
ユーフォリックは高揚メロディと合唱的ドロップ、ローは歪みキック・
スクリーチ・暗さ、エクストラローは極端なスクリーチとキックロール。
テンポ差は小さく、BPM単独では分離できない。
https://www.hdrr.info/rawstyle-vs-euphoric-hardstyle
https://www.beatkey.app/how-to-make-hardstyle-music
- スクリーチは共振フィルター／FM由来の甲高いリードで、核は
1–5kHzの共振ピーク帯域。アンチクライマックスはメロディ無しで
スクリーチ＋キックだけのドロップ。
https://armonai.app/en/genres/hardstyle-rawstyle
https://hardwavestudios.com/learn/sound-design/designing-screeches-and-leads
- 署名：拍ごとの強いサブ周期＋裏拍の低域の膨らみ＋
200–800Hzの歪み倍音の持続＋スクリーチ帯域のピーク性。

### 6.2 ガバー／ハードコア（160–190BPM）

- 160–190BPM、古典ロッテルダムは170–180中心。909キックを強く
クリップしてほぼ矩形波化し、tailが持続音＝ベースラインになる。
別途ベースはない。スウィングなし。
https://sonaa.ca/en/styles/hardcore/gabber/
https://www.beatkey.app/how-to-make-gabber-music
- 署名：拍間隔が短く tail の減衰が次拍までに終わらないため
低域の「谷」が浅い（デューティ比が高い）。矩形波化で奇数倍音が強く、
低中域比率が高い。演出は拍同期の単純反復と単色フィールドが合う。

### 6.3 ビッグルーム（128BPM）

- 126–130BPM、128が標準。巨大なキックと単純なリード、長い
スネアロールビルドが核。ドロップはほぼキック＋パーカッシブリードのみで、
拍の間に無音に近い隙間が残る。
https://clubreadymusic.com/how-to/make-a-big-room-track
https://aphelion.music/thump/big-room
- 署名：サブの拍周期性は強いが拍間の低中域持続は弱く、
オンセット密度が低い。演出は大振りで単純な型と強い対比、長い隙間。

### 6.4 テクノ（125–135BPM）

- クラブテクノ128–135、変化は16–64小節かけてフィルター・ノイズ・
小さな変化で緊張が上下する。大きなポーズとドロップ中心ではない。
ランブル（キックのリバーブを飽和・ローパスし拍間に膨らむ低音）が
低域を連続させる。
https://exnilo.co.uk/tools/arrangement-generator/techno/
https://www.elxr.net/guides/techno-rumble-ableton/
- 署名：サブ〜低域が拍間で途切れず、拍ごとの変調深度が浅い。
セクション境界の novelty が弱くエネルギー軌跡は台地状。演出は催眠的反復、
遅い切替、単色、フラッシュ抑制。

### 6.5 解析技術の裏付けと限界

- スペクトラルフラックス（半波整流）はエネルギー出現に反応し
減衰に反応しないためオンセット検出に適する。局所平均を引く適応閾値が標準。
https://www.stanleyjacob.dev/classes/computational-music-analysis
https://ismir2012.ismir.net/event/papers/049_ISMIR_2012.pdf
- セクション境界は編成・ダイナミクス等の変化を伴い、自己類似行列の
novelty 関数ピークが境界になる（Foote法）。ただし全体参照が必要で
リアルタイムには近似が要る。
https://www.audiolabs-erlangen.de/resources/MIR/FMP/C4/C4S4_NoveltySegmentation.html
- FFT4096は48kHzで時間窓85ms、周波数分解能11.7Hz/bin。
tok や32分ロールは窓内で潰れるため、オンセット時刻はビート格子への
PLL吸着で補うのが現実的。
https://patrace.app/guides/fft-size-and-time-windows
- 古典的ジャンル分類はスペクトル重心・ロールオフ・フラックス・
テンポ等の平均と分散を使う。
https://webhome.csc.uvic.ca/~gtzan/output/tsap02gtzan.pdf
- ジャンル推定は単一閾値の硬判定ではなく、スコアを
数秒〜十数秒の移動窓で蓄積し、ヒステリシス付きで保持する。
曖昧な間は中庸パラメータに寄せ、確定後に徐々に寄せる。→ R13

### 6.6 フラッシュ安全

- 秒3回を超えるフラッシュが光感受性発作の主なリスクとされ、
大きく明るい高コントラストほど悪い。短いバーストの方が一晩中ストロボより
効果的で優しい。4回/秒以下が推奨される。
https://synelabs.app/guides/dj-lighting-safety/
https://www.ticketfairy.com/blog/visual-language-for-bass-music-festivals-lasers-low-light-and-safety
- 全画面白フラッシュは最大4回/秒・輝度上限を維持。
ロール時はビーム角度・密度・色で表現し、全画面点滅を増やさない。→ R15

---

## 7. 実装可能な演出ルール表

### 7.1 セクション文法（R1, R5, R6, R7, R11, R17）

| セクション | reserve | 点灯率 | 速度感 | 色 | フラッシュ | 型プール |
|---|---|---|---|---|---|---|
| INTRO | 0.45 | 0.40 | 拍ロック、控えめ | 支配色中心 | 小 | GROOVE系 |
| GROOVE | 0.72 | 0.70 | バウンス＋チェイス | 70/25 | 拍の小フラッシュ | ファン/開閉/サーチ |
| BREAK | 0.30 | 0.12 | 半速、屋根シート | 単色寄り | なし | シート/カーテン/グリッド |
| BUILD | 0.35→1.0 | 段階追加 | 加速、狭まる | アクセント増 | 段階で増 | 収束/ピンポン/波 |
| 隙間 | フリーズ | ほぼ暗転 | 停止 | ― | なし | そのまま凍結 |
| DROP | 1.00 | 1.00→呼吸 | 全開、拍ロック | 70/25/白5 | 白は要所のみ | 爆散/クロス/X |
| ANTI | 0.82 | 0.85 | スクリーチ連動 | 対比強め | 部分的 | ファン開き/スパイラル |
| FINALE | 1.00 | 1.00 | 最大、最後に暗転 | 全色解放 | 最大（上限内） | DROP系 |

ビルド段階追加（R5）: buildProg を4段階に量子化し、点灯率
0.18 / 0.38 / 0.62 / 0.88、チェイス・バウンス・フラッシュも段階連動。
ビーム幅はビルドで最大25%狭め、ドロップで太くする（収束→解放）。

ドロップ呼吸（R7）: 4小節周期の1–2小節目=全解放、3–4小節目=
強度をジャンル別深度まで引き、同時に色役割をスワップ。次周期頭で再点火。

### 7.2 キュー規則（R2, R3, R4, R18, R20）

- パターン切替は小節頭のみ。周期はセクション×ジャンル（表7.4）。
- 色スワップは拍境界（ジャンル別周期）でのみ。
- パレット切替はドロップ発火時とドロップ外フレーズ境界のみ（R10）。
- チェイスはエミッタ位置の位相オフセットで横断し、アクセントに着地。
- Yバウンスはパルス同期、量はセクション×ジャンル。
- 位相は推定BPM連動＋ビート格子PLL。隙間中は位相をほぼ凍結（R6）。
- ドロップ再発火クールダウン32ビート（本物の次ドロップは16ビート後）。

### 7.3 帯域→演出対応（R12）

| 帯域 | 検出 | 演出 |
|---|---|---|
| サブ 20–60Hz | 拍周期・キック有無 | 脈動、セクション判定 |
| キック 60–150Hz | オンセット | ストロボ的脈動、バウンス |
| ロー 150–400Hz | 裏拍の膨らみ・歪み比 | ビーム幅、ジャンル推定 |
| ミッド 400Hz–2kHz | リード／メロディ持続・フラックス | アクセント色ビームの増光 |
| ハイ 2–6kHz | スクリーチ支配・オンセット | ファンを扇形に開く |
| エア 6–16kHz | ハットフラックス | 側面ビームのチラつき |
| 重心・高域上昇 | ライザー | ビルド判定、段階追加の裏付け |
| オンセット間隔短縮 | ロール | ビルド終盤の密度・角度加速 |

### 7.4 ジャンル推定とパラメータ（R13, R14）

推定特徴: BPM帯（最優先）、キック帯域シェア、歪み比
（ロー÷(サブ+キック)）、スクリーチ支配、オンセット密度、
セクション対比（ドロップ／ビルドの有無）、グルーヴ持続。
スコアをEMAで蓄積し、挑戦者が現行を上回ってから切り替える
（ヒステリシス）。GUIとログに推定ジャンルを表示する。

| パラメータ | ビッグルーム | テクノ | ハードスタイル | ガバー |
|---|---|---|---|---|
| BPM中心 | 128 | 130 | 150 | 175 |
| 支配色率 | 0.70 | 0.85 | 0.70 | 0.80 |
| 色スワップ周期 | 16拍 | 32拍 | 16拍 | 4拍 |
| パターン周期 DROP/通常 | 4/8拍 | 8/16拍 | 4/8拍 | 4/4拍 |
| ドロップ呼吸深度 | 0.68 | 0.88 | 0.76 | 0.85 |
| フラッシュ倍率 | 1.10 | 0.45 | 1.00 | 0.90 |
| チェイス倍率 | 0.80 | 0.50 | 1.00 | 1.20 |
| バウンス倍率 | 0.80 | 0.40 | 1.00 | 0.70 |
| GROOVE reserve | 0.72 | 0.55 | 0.72 | 0.78 |
| 型の寄せ | 大振り単純 | シート/格子 | 標準 | 交差/爆散 |

不明（推定が固まる前）は現行既定値（ハードスタイル寄り中庸）を使う。

### 7.5 儀式・ピークの希少性（R16）

- アンセムショー／ステージリビール／エンドショーは夜に一度の
儀式であり、希少だから効く。
- ENDSHOW（手動E）は全解放＋最後の暗転として維持。
通常ドロップで毎回最大儀式にしない（呼吸と温存がそれを担う）。

---

## 8. 研究 → 実装 対応表

| ルール | 研究知見 | 実装（main.cpp） |
|---|---|---|
| R1 温存と解放 | VELD「レーザーは調味料」、Decibel Dark Hours | セクション別 `reserve` 目標値＋点灯率 `litFrac`。ジャンルで GROOVE reserve 調整 |
| R2 小節キュー | 拍基準プログラミング（VELD）、フレーズ構造 | パターン切替は小節頭のみ、周期はセクション×ジャンル表 |
| R3 チェイス横断 | プロジェクター間オフセット（VELD） | エミッタ位置位相の強度チェイス、ジャンル倍率 |
| R4 Yバウンス | Y軸バウンス（VELD） | 発射口列の上下動、ジャンル倍率 |
| R5 ビルド段階追加 | スネアロール倍速化・ライザー段階 | buildProg 4段階量子化の点灯率、幅の収束 |
| R6 隙間フリーズ | ドロップ前1拍〜1小節の無音、暗転リビール | 隙間検知で暗転＋位相凍結、ダウンビート全解放 |
| R7 ドロップ呼吸 | コーラス前半だけレーザー（VELD） | 4小節周期の後半で強度引き＋色スワップ、深度はジャンル別 |
| R8 色予算70/25/5 | 2-Color Rule、50/50は安っぽい | ビーム色配分を支配/アクセント/白に変更、白はドロップ等のみ |
| R9 2色スワップ | grandMA 2-color cue list | 支配↔アクセント役割入替、周期はジャンル別 |
| R10 パレット切替時点 | 色は曲の部分ごと、ピークで1色足す | 自動切替はドロップ発火時＋ドロップ外フレーズ境界のみ |
| R11 型プール | ファン/シート/トンネルの使い所、幾何の署名 | セクション別プール＋ジャンル寄せ、類似型連続回避 |
| R12 帯域対応 | キック/スクリーチ/ハットの役割分担 | 表7.3の帯域→演出（ミッド→アクセント増光、ロー→幅を追加） |
| R13 ジャンル推定 | BPM帯・キック特性・歪み比・対比 | スコアEMA＋ヒステリシス、GUI/ログ表示 |
| R14 ジャンル別パラメータ | 128/150/175BPMの四角さと催眠性 | 表7.4のパラメータ表をコード定数化 |
| R15 フラッシュ規律 | 秒3回超がリスク、短いバースト | 白最大4回/秒・上限維持、ロールは角度/密度で表現 |
| R16 儀式の希少性 | アンセム/リビール/エンドショー | ENDSHOW維持、通常ドロップは呼吸で格付け |
| R17 リセット屋根 | Defqon「光の屋根」メンタルリセット | BREAKはシート/グリッド/カーテン中心、薄く |
| R18 着地の再現 | タイムコードのフレーム精度 | ビート格子PLL＋小節頭キューで近似 |
| R19 単色フィールド | RESISTANCE赤、Steel Yard緑、Thunderdome切替 | 支配色率をジャンル別に上げ、セクションで色世界を替える |
| R20 フェイク対策 | フェイクドロップ、キックロール | ドロップクールダウン＋ヒステリシス維持 |

## 9. 限界と未確認

- 写真・映像説明からの観察（単色支配等）は制作仕様ではなく傾向。
- ジャンル推定の閾値は設計目安であり、実曲での校正が必要。
特にビッグルームとテクノ（同BPM帯）の分離は対比・持続の推定に依存する。
- FFT4096の時間窓85msにより tok 単体分離やキック基音の精密推定は困難。
比率・ピーク性・軌跡の組み合わせで近似している。
- 実機（Windows＋プロジェクター）での見え方、セクション／ジャンル推定の
正確さ、突然ブラックアウトの解消はユーザー実機確認が最終判定。

---

## 10. 追加調査の統合（ハードダンス／EDM・テクノ／オペレーション）

以下は並行調査で得た追加知見を、既存ルール R1–R20 へ対応付けた統合メモである。
は出典に明記された内容、は1画面・レーザー＋フラッシュのみの
本アプリへの置き換えであり、実フェスの公式仕様ではない。

### 10.1 ハードダンス側の追加確認

- Defqon.1 Endshow は固定尺の音楽へ照明・レーザー・炎・パイロを
フレーム単位で合わせるタイムコード制作であり、突然の暗転や静かな passage は
ミスではなく対比のデザインとされる。
https://www.hardcultr.com/culture/defqon-1-endshow-how-it-is-built/
- Q-dance の Jonas Schmidt は各シーンをダンスに例え、期待通りと
その逆を使い分けて常に対比を探すと述べている。
https://hardnews.nl/en/3voor12-documentary-reveals-the-creative-process-behind-the-defqon-1-endshow/
- Masters of Hardcore ではアーティスト・イントロをタイムコードで
完全同期し、ライブ部分は自由演技へ切り替える。
https://plsn.com/articles/festival-spotlight/lasers-intensify-masters-of-hardcore-visuals/
- ハードスタイルの典型構成は Intro 16 / Kick 16 / Breakdown 32 /
Build 16 / Drop 32 / Breakdown 16 / Anti-climax 16 / Outro 16 小節で、
アンチクライマックスはメロディをスクリーチと硬いキックへ置換する。
https://exnilo.co.uk/tools/arrangement-generator/hardstyle/
- ドロップ直前の半拍無音、8小節フレーズ末尾のフィル／キックロール、
フェイクドロップが緊張と解放の装置になる。
https://exnilo.co.uk/tools/arrangement-generator/hardstyle/
https://hardmusic-culture.com/glossaire
- Defqon.1 は RED / BLUE / BLACK / UV / YELLOW / MAGENTA のように
ステージ色がジャンルと期待値を表示する。Thunderdome / Supremacy では
青レーザーと赤ウォッシュ、Decibel では緑＋青レーザーの支配が観測される。
https://en.wikipedia.org/wiki/Defqon.1
https://colee.one/work/thunderdome-2023
https://wololosound.com/cronicas/supremacy-2025-rawstyle/
- Rebelion「Overdose」の虹色レーザーは通常文法ではなく、
アクト固有の署名として特記される。
https://hardstyle.com/en/news/supremacy-2024-gelredome-10-years
- Qlimax のリビールでは幕・暗転・レーザー描画・一斉点灯を段階化し、
アンセムショーで全プロダクションを覚醒させる。
https://hardnews.nl/en/25810/
https://www.festivalling.com/reports/qlimax-equilibrium-2015/
https://www.ravejungle.com/2016/11/24/qlimax-anthem-show/

上記は R1 温存と解放、R6 隙間フリーズ、R8 色予算、R16 儀式の希少性、
R19 単色フィールド、R20 フェイク対策を裏付ける。アンチクライマックスでは
虹色ファンを広げるのではなく、色と本数を絞り、交差・爆散・サーチライト等の
硬い型へ寄せる現行プールが文法に合う。Power Hour の LEFT-RIGHT のような
群衆同期は、将来の参加型モード候補として残し、通常自動演出には混ぜない。

### 10.2 EDM／テクノ側の追加確認

- Ultra 2016 メインステージは左右対称構造で中心の DJ へ視線を集め、
RESISTANCE は工業的意匠と観客を包む自動昇降リグ、ストロボと色チェイスで
多層構造を定義する。
https://www.livedesignonline.com/concert/ultra-music-festival-2016
https://voluxlighting.com/news/production-insights/resistance-ultra-2025/
- Creamfields Steel Yard では A フレームの小型レーザー配列と、
客席上の「レーザーの天井」が使われた。シート高さは空間の圧迫／解放を変える。
https://plsn.com/newsroom/international-news/story-8/
http://www.lightingandsoundamerica.com/news/story.asp?ID=-720CJS
- Awakenings の視覚は物語ではなく音楽体験を強める抽象表現であり、
360°緑レーザーや動的構造が使われる。Time Warp では円形フレームと
色・角度同期による脈打つ光のトンネル、ビルド頂点でのレーザー解放が記録される。
https://www.edgepedia.org/awakenings-festival
https://www.instagram.com/p/DRWwTA3jRVj/
https://djmag.com/content/time-and-time-again
- 実務ガイドでは、イントロ／グルーヴは単色と遅い脈動、ブレイクは
ムーバーとストロボを切る、ビルドは8小節ごとに要素を1つ追加してストロボを
温存する、ドロップ直前に暗転する、ドロップ後は8小節で約20%引く、
ストロボは1曲2–3回の最大ヒットへ温存すると整理される。
https://www.nfgalindez.com/Cabinalux/guia-iluminar-techno
https://synelabs.app/guides/automatic-dj-lighting/
- 色は拍ごとではなくフレーズごとに変え、主要変化は8小節フレーズの
1拍目に置く。grandMA Phaser の phase spread / Wings / Blocks / Groups は
左右対称、中央集中、外向きのチェイス横断を作る。
https://sirenmix.com/blog/dj-phrasing-guide
https://www.nfgalindez.com/Cabinalux/guia-iluminar-techno
- Pangolin の空中効果語彙は hot beams / fans / sheets / tunnels /
liquid sky / audience scanning で、シートは偽の天井として上下で空間の感じを変える。
https://pangolin.com/en-ca/blogs/news/types-of-laser-shows
https://beam.cold.fyi/scanning/

上記は R2 小節キュー、R3 チェイス横断、R5 ビルド段階追加、
R7 ドロップ呼吸、R10 パレット切替時点、R11 型プール、R15 フラッシュ規律を
裏付ける。本アプリでは画面端4辺を発生源とする既存48ビーム構成が
「全方向から来る」EDC 型の代替になり、テクノ推定時は支配色率0.85、
色スワップ32拍、パターン周期8/16拍、フラッシュ倍率0.45で単色・反復・
低フラッシュへ寄せる。

### 10.3 バスキング／タイムコードの判断

- タイムコードは再現性と精度に優れるが曲順変更や即興で崩れ、
バスキングは準備済みキュー／パレット／エフェクトをその場で演奏する行為である。
ハイブリッド運用ではベースをタイムコードにし、オペレーターがバーストや色を注入する。
https://www.ticketfairy.com/blog/lighting-for-bpm-festivals-timecode-vs-busking
- ShowKontrol は Pro DJ Link から BPM・波形・再生位置を受け、
照明・映像・レーザー・FX へ渡す。Pangolin BEYOND のライブ操作では
色・明るさ・FX・キュー・ブラックアウトを手元へ置く。
https://en.wikipedia.org/wiki/Showkontrol
https://nicelasers.com/blogs/laser-design-academy/beyond-vs-quickshow-midi-controller
- Depence プリビズでは照明・レーザー・映像・パイロ・キネティックを
同一ファイルで組み、Defqon.1 RED では約34,000のタイムコードイベントが
樹形構造で管理された。
https://www.syncronorm.com/newsitem/defqon1-depence
https://www.syncronorm.com/newsitem/defqon-2026

未知曲を扱う本アプリは完全タイムコード型ではなく、
「バスキング用ビルディングブロックを自動演奏する」形が正しい。
固定するのは暗転、白フラッシュ上限、ドロップ解放、色切替境界であり、
即興するのはパターン選択、チェイス、シート、ビーム密度である。
検知失敗時は完全暗転へ落とさず、安全なルックと無音ゲート条件を分離する。


## v7 追記: レパートリーとビート（2026-12-19 実機フィードバック）

- R21 ファンの角度符号: 下段ファンは外向きに開くのが正しく、符号を誤ると
  全パターンが中央収束に見える。単調さの主犯はパターン数ではなく
  ジオメトリの収束バイアスだった。
- R22 放射収束はビルド専用: 中央放射は「締め上げ」の記号であり、
  常駐させると記号性が消えて白飛びした壁になる。ビルド終盤に一度だけ。
- R23 余白は演出の一部: 点灯率上限（パターン別×セクション別）と
  白コア抑制で黒を残す。画面占有率はコンタクトシート計測で平均17%。
- R24 打点の階層: キック=開き/伸び/跳ね、スネア=アクセント閃光、
  ハット=側面の刻み、フィル=小節末の加速。連続モーフィングより
  拍量子化スナップ+減衰が「曲に当たっている」感覚を作る。

## 11. 一晩研究（2026-12-19 20:00–12-20 06:00 JST）

指示: ジャンル推定が粗い。Lo-Fi等の静かなジャンルを除くあらゆる
ダンスミュージックのライブ映像・演出を徹底研究し、ジャンル推定と
ジャンル別演出へ反映する。各ジャンル代表曲10曲以上を査定する。

### 11.1 査定総数

総査定 **367曲**（ジャンル別査定表は付録A/B/Cに全文収録。
BPMは出典確認／換算／推定を各表に明記。構造はジャンル標準形からの
査定を含み、全曲波形実測ではない）。

- ハードダンス系 136曲: ハードスタイル(euphoric)12 / RAW12 / ザグ11 /
  ガバー・ハードコア12 / フレンチコア12 / アップテンポ12 /
  ローテンポ13 / ジャンプスタイル12 / UK・ハッピーハードコア14 /
  スピードコア14 / インダストリアルハードコア寄り12
- ハウス／テクノ系 151曲: ビッグルーム12 / プログレッシブハウス12 /
  フューチャーバウンス11 / テックハウス12 / ハウス一般12 /
  エレクトロハウス12 / ダッチハウス11 / メルボルンバウンス12 /
  ムーンバートン11 / ピークタイムテクノ12 / ハードテクノ12 /
  インダストリアル11 / ミニマル寄り11
- トランス／ベース系 80曲: アップリフティング10 / サイケ・ゴア10 /
  ハードトランス10 / ダブステップ・リディム10 / ドラムンベース10 /
  フューチャーベース10 / トラップ・EDMトラップ10 / ブレイクコア寄り10
- K-POP/アイドル系は10曲査定対象外（理由: 音響的に単一分布でなく
  分類候補にできない。演出文法のみ輸入: ファンダムカラー支配、
  キメ同期、ライトスティック客席ピクセル化。付録C参照）。
- ジャンプスタイル／UKハードコア／スピードコア／エレクトロ／
  ダッチ／メルボルン／ムーンバートン／ミニマル／ハードトランス／
  ブレイクコアは査定したが、推定器の独立クラスにはしない
  （理由は11.4。近傍クラス＋属性で吸収する方が誤判定が少ない）。

### 11.2 判別の決め手（要約）

- **RAW vs 通常ハードスタイル**: 同じ約150BPM帯でBPM判定不可。
  ドロップ主役が歌えるsupersaw/ボーカル＋長い映画的ブレイク＝
  euphoric、強歪みキック＋スクリーチ＋キックロール＋
  アンチクライマックス＝RAW。中間rawphoricがあるため二値でなく
  連続スコア。リバースベース明確＝classic/euphoric寄り、不在で
  キックtailが占有＝RAW/ザグ。
  https://www.hardcultr.com/guides/raw-vs-euphoric-hardstyle-explained-2026/
  https://www.edgepedia.org/rawstyle
- **UPTEMPO vs LOWTEMPO**: 同一のpiep/zaag系キック語彙。
  アップテンポは185–220（中心200–210）、テール短縮、高密度ロール。
  ローテンポ（実態はslowtempo/rawtempo、単独ジャンル名の定着は
  未確認）は同じキックを多くは170未満（slowtempo 90–140帯／
  rawtempo 160例）まで引き伸ばし、尾長と「間」が衝撃。
  https://putsch.org/en/journal/uptempo/
  https://putsch.org/en/journal/tableau-bpm/
- **ザグ有無**: ジャンルでなくキック属性。鋸波を飽和させた有調
  テールで、中域倍音比の高さとtail持続（唸り続ける）が署名。
  サブ量だけでは判定不可。RAW→アップテンポ→ハードテクノ/
  ダブステップへ越境するため、推定器では「ZAAG属性0–1」の
  別軸フラグとし、演出ではビーム太さ・斜めスラッシュ寄せに反映。
  https://hardmusic-culture.com/glossaire
  https://sonaa.ca/en/styles/hardcore/rawstyle/
- **フレンチコア vs アップテンポ**: 同じ約200でも、毎裏拍に
  規則的に跳ねる尾バウンス＋旋律性＝フレンチコア、飽和＋
  不規則ロール＋スクリーチ＝アップテンポ。
  https://sonaa.ca/en/styles/hardcore/frenchcore/
  https://putsch.org/en/journal/frenchcore-origines/
- **ハードテクノ vs インダストリアル**: BPM≥145＋レイヴスタブ＋
  ドロップ設計＝ハードテクノ。金属/ノイズ帯域＋無調＋130–150＝
  インダストリアル。速度でなくテクスチャが決め手で境界例が多い。
  https://bpmlab.io/guides/techno-bpm
  https://ableton.onefootstep.us/reference/genre-tempo-map.html
- **プログレッシブ vs ビッグルーム/トランス**: ドロップに
  コード/歌唱が残るか、キック＋単音に痩せるか。vsトランスは
  BPM（124–128 vs 136–142）と「メロディを抜いて成立するか
  （グルーヴ主導＝プログレ）」。
  https://genre-ai.app/genre/progressive-house
  https://www.classictrance.com/progressive-house-vs-progressive-trance
- **フューチャーバウンス vs ビッグルーム**: 跳ねるベースの
  シンコペ＋プラック旋律＋明るいブレイク（126–130）。
  vsメルボルンは単音シーソー＋ホーンならメルボルン。
  https://www.melodigging.com/artist/reverse-111183
  https://genre-ai.app/genre/future-house
- **テックハウス vs ハウス/テクノ**: 丸いオフビートベース＋
  シャッフル＋短いチョップ。歌唱/コード主導ならハウス、
  ランブル＋ライド16分ならピークタイムテクノ。
  https://sonaa.ca/en/styles/minimal/tech-house/
  https://taxonomydj.com/en/blog/what-is-tech-house/
- **トランス vs サイケ**: アップリフティング＝オフビート8分
  ベース＋32–64小節ブレイク、サイケ＝拍間3つの16分ローリング
  （K-B-B-B）＋ルート8–32小節不変、ハードトランス＝同骨格＋
  キック歪み比高＋ブレイク短い。
  https://ableton.onefootstep.us/genres/psytrance.html
  https://timbr.music/blog/trance-vs-psytrance
- **ベース系はスネア位相が核**: ダブステップ/FB/トラップ＝
  スネア3拍目のみ（ハーフタイム）、DnB＝174でスネア2・4。
  オクターブ誤判定（140↔70、174↔87）対策として倍テンポ
  エイリアスでもスコアする。ハーフタイム3者の分離は
  808グライド＋ハット三連＝トラップ、中域グロウル＋サブ主役＝
  ダブステップ、7th/9thスーパーソウ和音＋LFO呼吸＝FB。
  https://ableton.onefootstep.us/genres/dubstep.html
  https://ableton.onefootstep.us/genres/drum-and-bass.html
  https://sonaa.ca/en/styles/bass/future-bass/
- **ガバー vs UK/ハッピー**: 同170帯でも、クリーンキック＋
  オフビートバウンス＋ピアノ/スーパーソウ＋長調ボーカル＝UK側。
  ガバーは909矩形クリップ、キック尾＝ベース、裏拍が空く。
- **ブレイクコア**: BPM確信度低・オンセット間隔分散大そのものが
  特徴だが、誤検出暴走防止のため独立クラスにせず確信度低下で扱う。

### 11.3 ライブ演出文法（追加確認）

- ハードダンス（Defqon/Qlimax/Dominator/MoH/Thunderdome/
  Supremacy）: タイムコード事前制作＋ライブ部はルック集選択の
  二層構造（本アプリのパターンプール＋拍タイマーと同型）。
  レーザーは常時でなく特別な瞬間に温存解放。RAW/インダストリアル
  は単色支配。200+BPMでは大振りチェイスを実質ハーフタイム化、
  ローテンポはスイープを拍間隔に比例して長く（最太・最少・最遅）。
  ストロボ/暗転はドロップ頭・ロール・境界に限定。
- ハウス/テクノ（Tomorrowland/Ultra/EDC/RESISTANCE/Awakenings/
  Time Warp）: プログレ/トランス系は長いブレイクで単色シートを
  薄く、ドロップで色世界を替える。テクノ/インダストリアルは
  単色フィールド＋遅い切替＋フラッシュ抑制。フューチャーバウンス/
  フレンチコアはバウンス同期の上下動とチェイスが主役。
- トランス/ベース（ASOT/Transmission、Lost Lands、EDC bassPOD、
  Rampage、Ozora/Boom）: トランスは上下ミラー配置と長い温存、
  ダブステップはドロップ頭の一斉点火＋暗転対比、DnBは高速
  チェイスと斜めの刻み、サイケはUV/蛍光的な単色＋連続ローリング
  に合わせた途切れない横断。詳細と出典は付録A/B/C。

### 11.4 推定器の分類（19クラス＋ZAAG属性）

HOUSE / PROGRESSIVE / BIGROOM / FUTURE BOUNCE / TECH HOUSE /
TECHNO / HARD TECHNO / INDUSTRIAL / TRANCE / PSY / DUBSTEP /
DNB / FUTURE BASS・TRAP / HARDSTYLE / RAW / GABBER・HARDCORE /
FRENCHCORE / UPTEMPO / LOWTEMPO、＋ZAAG属性0–1。

独立クラスにしない査定ジャンルと吸収先:
ジャンプ→HARDSTYLE寄り（145・短キックは近傍）、UK/ハッピー→
GABBER帯＋melodic/vocal高で演出は明るく（誤差許容）、
スピードコア→UPTEMPO（密度追従は将来課題）、エレクトロ/ダッチ→
BIGROOM、メルボルン→FUTURE BOUNCE、ムーンバートン→HOUSE
（100–114はBPMで外れるため確信度低下）、ミニマル→TECHNO、
ハードトランス→TRANCE/PSY間、ブレイクコア→確信度低下で中庸演出。
増やしすぎて判別不能にしない、という指示への回答である。

特徴量: BPM＋確信度（拍間隔MAD）、キック帯域シェア、歪み比、
サブ量、オフビートベース（位相ビン低域比）、ローリング16分
（拍間低域フラックス）、スネア位相（3拍目＝ハーフ／2・4＝
バックビート）、オンセット密度、ハット、スクリーチ支配、
ボーカル帯域、メロディック占有、ノイズ帯域、対比EMA、
グルーヴ持続、tail duty（拍後半の低域残存）、バウンス
（裏拍ミッドフラックス比）、キック疎密度、ZAAG属性。
EMA（τ6s）＋ヒステリシス（挑戦者が現行+0.07超）で安定化。
GUIに推定ジャンル＋確信度＋2位、ZAAG表示。ログに全特徴量。

混同行列（合成特徴、400件/クラス、研究プロファイル中心＋
ノイズ。分類器ロジックの検証であり実曲精度ではない）:
全体93.8%。弱い所は想定通りハウス系内部（FUTURE BOUNCE 76%→
PROGRESSIVE、TECH HOUSE 77%→HOUSE/TECHNO）とLOWTEMPO 76%
（→INDUSTRIAL）。詳細は simulate.py 出力とREADME v11節。

### 11.5 ジャンル別演出パラメータ

支配色率/色スワップ周期/パターン周期（DROP/通常）/ドロップ呼吸/
フラッシュ/チェイス/バウンス/GROOVE reserve/位相速度は
main.cpp genreParams() が正。方針: 催眠系（HOUSE/PROGRESSIVE/
TECH HOUSE/TECHNO）は通常8拍・単色寄り・フラッシュ抑制、
ドロップ系（BIGROOM/FUTURE BOUNCE/TRANCE/FB）は呼吸深く色を替える、
高速硬質系（RAW/GABBER/UPTEMPO/LOWTEMPO）は単色支配・4–8拍
スワップ・交差/ブリンク/チェイス寄せ、バウンス系（FUTURE
BOUNCE/FRENCHCORE）はバウンス倍率最大、DnBはチェイス最大、
PSYは途切れない横断、INDUSTRIALは支配色率最大級。
ZAAG属性>0.62でビーム太さ+28%・斜めスラッシュ寄せ。
維持事項: 65パターン、放射収束BUILD専用、拍数タイマー切替
（ドロップ2ビート、催眠系は4ビート）、エミッタグロー無し、
音量ダイナミクス、無音暗転、CLUBプリセット。

### 11.6 静止パターン修正

洗い出し: WALL TILT HARD（2拍保持）、DIAGONAL RAIN / X SLASH
LEFT・RIGHT / CROSSHATCH WEAVE / COMET TAILS（barStep段差のみ）、
WALL COLUMNS FAST / WALL HORIZON DROP / BEAT BLINK / ZIGZAG
FENCE / CROWN SPIKES等の拍段差図形が、キック間は静止画に見えた。
左上→右下の斜め線は DIAGONAL RAIN（27）と WALL VERTICAL RAIN
（46）/COMET TAILS（60）系が該当。
修正: 全パターン共通の反静止モーション層（拍ロック連続スイープ＋
進行波＋長さ呼吸＋明度波、セクション倍率、隙間フリーズ中のみ停止）。
斜め/壁系（1,17,27,41,42,43,46,60,64）はスイープ増強＋発射口
スライド。チェイスも全セクションに下限を設定。
数値検証（最悪ケース＝基礎図形完全静止、DROP）: 全65型で
角度移動量 最小0.171 rad/拍、近静止最長117ms。
DIAGONAL RAINは0.346 rad/拍・近静止33ms。

### 11.7 限界

- 個別曲BPMの一部とザグ候補の一部は推定/換算（付録に明記）。
- レーザー本数・太さの絶対値とストロボ頻度の定量現場データは
  公開出典で安定確認できず、相対文法＋相対値として翻訳した。
- 推定器の閾値は研究プロファイルからの設計目安。実曲での校正が
  必要で、特にハウス系内部とLOWTEMPO/INDUSTRIAL境界は
  GUIの2位表示とログを見て調整する前提。
- 実機（Windows＋プロジェクター）未確認。


---

## 付録A ハードダンス系査定（136曲）

# プロジェクターレーザー一晩研究 フェーズ1 担当A（ハードダンス系）

- 作成: 2026-12-19夜 / 乃木単独作業（Crosswalkの劉銘軒/リュウには回していない）
- 対象11ジャンル: ハードスタイル(通常/euphoric)、RAW(rawstyle)、ガバー/ハードコア、フレンチコア、アップテンポ、ローテンポ、ザグ(zaag kick)、ジャンプスタイル、UKハードコア/ハッピーハードコア、スピードコア、インダストリアルハードコア寄り
- 方法: browser.search / browser.open を多数使用。出典URLはツール結果からverbatimコピーし各節に記録。BPMは出典確認を優先し、未確認は「推定」と明記。楽曲構造は出典のあるジャンル標準形を各曲性格で補正した査定を含む（各部に明記）。

## 総査定曲数: 136曲

| ジャンル | 査定曲数 |
|---|---:|
| ハードスタイル（通常/euphoric） | 12 |
| RAW（rawstyle） | 12 |
| ザグ（zaag kick） | 11 |
| ガバー/ハードコア | 12 |
| フレンチコア | 12 |
| アップテンポ | 12 |
| ローテンポ（slowtempo/rawtempo） | 13 |
| ジャンプスタイル | 12 |
| UKハードコア/ハッピーハードコア | 14 |
| スピードコア | 14 |
| インダストリアルハードコア寄り | 12 |
| **合計** | **136** |

全ジャンル10曲以上を満たす。構成: 第I部=横断合成（判別特徴・演出文法・実装パラメータ案）、第II部=A-1（HS/RAW/ザグ）、第III部=A-2（ガバー/フレンチコア/アップテンポ/ローテンポ）、第IV部=A-3（ジャンプ/UK・ハッピー/スピードコア/インダストリアル）。

---

# 第I部 横断合成

# 担当A 横断合成: 判別特徴・演出文法・実装パラメータ案

作成: 2026-12-19夜 フェーズ1担当A統括。曲別査定は part1〜3 を参照。本章はジャンル横断の決め手と、プロジェクターレーザー実装へ落とす数値案（研究からの翻訳であり、実測閾値はシミュレーションで要検証）。

## 1. BPM帯マップ（出典付き要約）

| ジャンル | BPM帯 | 決め手（BPM以外） |
|---|---|---|
| ジャンプスタイル | 140-150（中心145） | 短く乾いたキック（約150ms）、軽いリバースベース、クラップ2・4、単純メロディ、スクリーチ無し |
| ハードスタイル euphoric | 150-155 | ピッチドキック（tok+有調テール）、リバースベース、スーパーソウ旋律・歌唱ボーカル、長い映画的ブレイク |
| RAW / rawstyle | 150-160（155-160寄り） | 強歪みキックが主役、スクリーチ、キックロール、アンチクライマックス、旋律最小 |
| ザグ（zaag kick） | ジャンルでなくキック型。RAW 150-160 / アップテンポ200+ / ハードテクノ・ダブステップへ越境 | 鋸波を飽和させた長い有調テール、高調波豊富、うなる/切る質感、パンチ弱め〜無しの場合あり |
| ガバー | 160-190（古典170-180） | 909を潰して矩形波化したキック＝ベース、フーバー、映画サンプル、ハッケン |
| メインストリーム・ハードコア | 165-180 | 整ったキック、構造明瞭、暗め |
| UK/ハッピーハードコア | 165-180（中心170-172） | オフビート・バウンスベース＋開ハット、ピアノ/スーパーソウ、長調・高ピッチ/歌唱ボーカル、キックは比較的クリーン |
| インダストリアル・ハードコア | 160-200 | 機械的・金属的パーカッション、ノイズ、無調/不協、キック歪み＋ランブル |
| インダストリアル・テクノ（参考境界） | 130-160（古典130-145） | テクスチャが本体。速度でなく金属・ノイズ・歪み。ハードテクノ145-160と重なる |
| フレンチコア | 190-210（中心200、セット180-220） | キック内蔵オフビート・バウンス（裏拍ベース）、旋律的キックテール、跳ねる |
| アップテンポ | 185-220（中心200-210、200超が典型） | 飽和が言語。piep/zaag/ダブルキック、キックロールが旋律代わり、旋律後退、オフビートベース弱い/無し |
| ローテンポ/スローテンポ | 可変、多くは170未満、時に100前後まで | アップテンポ/RAWのキックを劇的に遅くし引き伸ばす。間隔の広さ自体が衝撃。ザグ/マイクロウェーブキックの長尺化 |
| スピードコア | 250/300-600（定義揺れ） | キック60-120ms、バーストが音高化、スネアほぼ無し、無音カットが動的手段 |

出典:
- BPM横断表（hard techno 145-160 / hardstyle約150 / gabber 160-190 / frenchcore約200 / uptempo 200-220 / speedcore約300、slowtempoは170未満が多い、industrial hardcore 160-200、happy hardcore約170）: https://putsch.org/en/journal/tableau-bpm/
- RAW vs euphoric（RAW 150-160・強歪み・スクリーチ、euphoric 150-155・ピッチドキック・スーパーソウ・ボーカル）: https://www.hardcultr.com/guides/raw-vs-euphoric-hardstyle-explained-2026/
- 同比較（rawphoric=RAWキック+euphoric旋律、xtra raw）: https://www.hdrr.info/rawstyle-vs-euphoric-hardstyle
- ハードスタイル/RAW/ハードコア/アップテンポ比較: https://hardstylemaniacs.com/2026/12/hardstyle-vs-rawstyle-vs-hardcore-vs-uptempo/
- ザグ定義（鋸波テール、2010年代後半から普及）: https://hardmusic-culture.com/glossaire
- ザグ（RAW/アップテンポ/ハードテクノ向け、切る・うなる有調テール、単なる大音量版ではない）: https://www.audiartist.com/free-serum-2-zaag-kicks-presets/
- アップテンポ（200超、piep/zaag/double kick、フレンチコアとの差=バウンス対飽和）: https://putsch.org/en/journal/uptempo/
- スローテンポ（RAW/アップテンポ勢がテンポを劇的に落としzaag/microwaveキックを引き伸ばす）: https://theorangecourier.com/the-slowtempo-mania-is-the-hard-dance-scene-recycling-itself/
- フレンチコア（190-210、キック内オフビート、旋律的ベース）: https://sonaa.ca/en/styles/hardcore/frenchcore/
- フレンチコア制作（200中心、裏拍歪みベースが本体）: https://nameonthebeat.com/en/blogs/alles-over-beats/how-to-make-frenchcore-in-fl-studio
- ジャンプスタイル（140-150、短い乾いたキック、軽いリバースベース、スクリーチ無し）: https://sonaa.ca/en/styles/hardcore/jumpstyle/
- ハッピーハードコア（165-180、ピアノ、高ピッチボーカル、オフビート）: https://sonaa.ca/en/styles/hardcore/happy-hardcore/
- UKハードコア（170-180、スーパーソウ、歌唱ボーカル、整った制作）: https://sonaa.ca/en/styles/hardcore/uk-hardcore/
- ガバー（160-190、潰した909、フーバー、構造）: https://sonaa.ca/en/styles/hardcore/gabber/
- スピードコア（250超、キック60-120ms、無音カット）: https://sonaa.ca/en/styles/hardcore/speedcore/
- インダストリアル境界（industrial techno 130-160はテクスチャ、hard techno 145-160、industrial hardcore 160-200）: https://putsch.org/en/journal/tableau-bpm/ および https://putsch.org/en/journal/lire-le-spectre/

## 2. 判別の決め手（実装特徴量への翻訳）

前提: BPM単独では決まらない（出典も「マーカーであって国境ではない」と明記: https://putsch.org/en/journal/tableau-bpm/ ）。DJピッチ±8%でも帯がずれる。よって BPM確信度 × キック質感 × 裏拍構造 × 旋律/ボーカル × オンセット密度 の多特徴スコアが必須。

### 2.1 RAW vs 通常/euphoric ハードスタイル（最重要・同BPM帯）
- 同じ約150BPM・リバースベース基盤。差は「キックが脇役か主役か」。
- euphoric: キックはピッチドで音楽的（tok明確、テール有調だが旋律の下）、スーパーソウ/コード/歌唱ボーカル帯域（中高域の持続旋律エネルギー）大、ブレイク長く映画的（32小節級）、クライマックスは合唱型。
- RAW: キック歪み比大（中域高調波/クリッピング成分、テール長・不協）、スクリーチ支配（2-6kHz付近の狭帯域・ピッチ下降する持続/反復）、旋律持続エネルギー小、キックロール（16分/三連バースト）頻出、アンチクライマックス（旋律を外してスクリーチ+硬いキック）頻出、ブレイクは暗い映画的だが短めに戻る。
- 中間: rawphoric（RAWキック+euphoric旋律）。二値でなく連続スコア（rawness 0-1）にし、0.4-0.6は表示上「RAWPHORIC」または上位2つ併記が正直。
- 特徴量化案: screechRatio（2-6kHz狭帯域ピーク持続）、melodySustain（中高域持続+ボーカル帯域）、kickDistortion（キック直後100-250msの中域/低域比・波形平坦度）、kickrollRate（拍外キック級オンセット/小節）、breakLengthEMA。
出典: https://www.hardcultr.com/guides/raw-vs-euphoric-hardstyle-explained-2026/ / https://www.edgepedia.org/rawstyle / https://musicproductionwiki.com/articles/how-to-recreate-the-hardstyle-kick

### 2.2 UPTEMPO vs LOWTEMPO（同一キック語彙、テンポと間隔が逆）
- 共有: piep/zaag/マイクロウェーブ系の飽和キック、スクリーチ、ミーム/シャウト、旋律後退。
- UPTEMPO: 185-220（中心200-210）。拍間隔約273-324ms。キックテールは200ms級に短縮。キックロール/ダブルキックでオンセット密度が拍の2-4倍。休止ほぼ無し。踊りはハーフタイム化。
- LOWTEMPO/SLOWTEMPO: 同じキックを劇的に遅く（多くは170未満、時に100前後）引き伸ばす。拍間隔が広く、キック1発の持続・うなりが聴きどころ。オンセット密度は低いのに1発の歪み持続が長い。衝撃は「間」と「長さ」。
- 誤判定注意: アップテンポのハーフタイム・ブレイク（100BPM感）をローテンポと誤認しない。判定はドロップ区間の拍間隔EMA＋キック持続長で、ブレイク中はジャンルを保持（ヒステリシス）。ローテンポはドロップ自体が遅い。
- 特徴量化案: dropBPM（キック級オンセット間隔の中央値）、kickTailDuration（低中域エネルギー持続）、onsetDensityPerBeat、gapRatio（無音/低エネルギー区間の割合）。
出典: https://putsch.org/en/journal/uptempo/ / https://theorangecourier.com/the-slowtempo-mania-is-the-hard-dance-scene-recycling-itself/ / https://sonaa.ca/en/styles/hardcore/uptempo-hardcore/

### 2.3 ザグキック有無（ジャンルでなく属性フラグ）
- 定義: 鋸波を重く飽和させた有調テール。切る・うなる・ざらつく高調波。従来キックより長め。パンチ（tok）が弱い/非過渡的な型もある。
- 音響署名案: (a) キック直後150-350msに中域（300Hz-3kHz）高調波エネルギーが低域に対して高い、(b) テール中の振幅/スペクトル重心のうねり（LFO的モジュレーション）、(c) ピッチ下降が緩やかで有調持続が長い、(d) サブ（<60Hz）比率は型により低め（「高域の壁でベースが無い」批判もあった）〜近年の型は低域を戻す、(e) スクリーチと帯域競合するほど広帯域。
- 越境: RAW（150-160）→アップテンポ（200+）→ハードテクノ/ダブステップ等へ拡散。よって推定器ではジャンル候補にせず「ZAAG属性 0-1」を別軸で出し、演出側でビーム質感（太さ・うねり・チェイス速度）に反映するのが正しい設計。ユーザー指定で分類候補検討対象だが、研究結論としては属性フラグ推奨。
出典: https://hardmusic-culture.com/glossaire / https://www.audiartist.com/free-serum-2-zaag-kicks-presets/ / https://idmforums.com/t/mechas-guide-to-modern-hardcore-techno-genres/7808/3

### 2.4 その他の境界
- フレンチコア vs アップテンポ: 同じ約200でも、裏拍バウンスベースの有無（オフビート低中域エネルギー比）が決め手。フレンチコアは跳ね、アップテンポは飽和とロール。出典: https://putsch.org/en/journal/uptempo/ / https://sonaa.ca/en/styles/hardcore/frenchcore/
- ガバー vs メインストリームHC vs UK/Happy: 同じ170帯でも、ガバー=潰れた矩形キック+フーバー+暗いサンプル、UK/Happy=クリーンなキック+オフビートバウンス+開ハット+ピアノ/スーパーソウ+長調ボーカル。開ハット裏拍と旋律持続が分離子。
- ジャンプスタイル vs ハードスタイル: 145中心、キック短い（約150ms）・乾く、クラップ2・4（ハードスタイルは3拍目クラップ型が多い）、単純旋律、スクリーチ/長いブレイク無し。
- インダストリアルHC vs ハードテクノ: BPM重なり（HC 160-200 / HT 145-160）。金属パーカッション・ノイズ持続・無調性・ランブル（キック間の低中域うなり）が高いほどインダストリアル。ただし「インダストリアルは速度でなくテクスチャ」なので、150前後でも属性として出る。ジャンル名表示は BPM≥160でINDUSTRIAL HC、145-160はHARD TECHNO+industrial属性が無難。
- スピードコア vs アップテンポ/テラー: 250超でキックが音高化し始める。オンセット間隔<240ms持続＋スネア消失＋無音カット。BPM推定は倍/半分誤認に注意（300を150と読む）。演出は拍追従でなく密度/質感追従に切替。

## 3. ライブ演出文法（Defqon/Qlimax/Dominator/MoH/Thunderdome/Supremacy）

確認できた制作事実:
- Defqon.1: 全ステージのショーはタイムコードベースで事前制作、レーザー/SFX/パイロも含め事前プログラミング。出典: https://www.syncronorm.com/newsitem/defqon1-depence
- Defqon.1 Endshow: 15分級、花火・レーザー・声・音楽の総動員。昼のPower Hourはレーザーが効かないため他要素で盛る（＝暗さが前提条件）。出典: https://hardnews.nl/en/the-bosses-of-q-dance-and-sensation-about-end-shows/
- Defqon.1豪州版の機材例: ビーム26台、ストロボ35台、LEDパー約200台等（規模感の参考。プロジェクター1面へは比率だけ翻訳）。出典: https://www.showtech.com.au/10-year-anniversary-edition-of-defqon-1-in-australia/
- Qlimax: レーザーショーは専任オペレーター、照明3卓。2023年は「光と闇の対比」を物語化。最終回2024は17ショー分のタイムコード映像（通常6-9）。出典: https://en.wikipedia.org/wiki/Qlimax / https://www.syncronorm.com/newsitem/qlimax-2023-interview / https://twofiftyk.com/en/project/qlimax
