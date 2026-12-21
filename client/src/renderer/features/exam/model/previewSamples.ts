import type { ContentDocument, ContentNode, QuestionTypeCode, Stimulus } from "@shared/models";

export const text = (value: string): ContentDocument => ({ blocks: [{ type: "text", text: value }] });
const para = (value: string): ContentNode => ({ type: "paragraph", children: [{ type: "text", text: value }] });
const doc = (...nodes: ContentNode[]): ContentDocument => ({ blocks: nodes });
const content = (position: number, label: string, document: ContentDocument): Stimulus => ({ position, label, content: document });
interface SampleQuestion { prompt: ContentDocument; options: string[]; correct: number; target: string | null }
export interface TypeSample { sharedAudio?: boolean; instruction: string; stimuli: Stimulus[]; questions: SampleQuestion[]; transcript: string | null }
const q = (prompt: string, options: string[], correct = 1): SampleQuestion => ({ prompt: text(prompt), options, correct, target: null });

export function createTypeSample(type: QuestionTypeCode, id: number): TypeSample {
  const mark = `g${id}-target`, blank1 = `g${id}-blank1`, blank2 = `g${id}-blank2`;
  const marked = (before: string, value: string, after: string) => doc({type:"paragraph",children:[
    {type:"text",text:before},{type:"marked_text",id:mark,text:value,underline:true},{type:"text",text:after},
  ]});
  const gap = (before: string, after: string) => doc({type:"paragraph",children:[
    {type:"text",text:before},{type:"blank",id:blank1},{type:"text",text:after},
  ]});
  const simple = (instruction: string, question: SampleQuestion): TypeSample => ({instruction,questions:[question],stimuli:[],transcript:null});
  switch(type) {
    case "kanji_reading": return simple("下線の漢字の読み方として、最もよいものを選んでください。",
      {...q("",["しゅっぱつ","しゅうはつ","しゅつぱつ","しゅぱつ"]),prompt:marked("電車は九時に","出発","します。"),target:mark});
    case "orthography": return simple("下線の言葉を漢字で書くとき、最もよいものを選んでください。",
      {...q("",["予約","予習","予定","約束"]),prompt:marked("ホテルを","よやく","しました。"),target:mark});
    case "word_formation": return simple("言葉の組み立てを考えて、空欄に入るものを選んでください。",
      {...q("",["再","不","未","無"]),prompt:gap("この瓶は洗って、","利用できます。"),target:blank1});
    case "contextual_expression": return simple("文の意味に合う言葉を選んでください。",
      {...q("",["持って","走って","読んで","閉めて"]),prompt:gap("今日は雨なので、傘を","行きます。"),target:blank1});
    case "paraphrase": return simple("下線の言葉に意味が最も近いものを選んでください。",
      {...q("",["簡単","親切","静か","危険"]),prompt:marked("この問題はとても","やさしい","です。"),target:mark});
    case "usage": return simple("示された言葉の使い方として、最もよい文を選んでください。",
      {...q("",["旅行の前にホテルを予約しました。","空が予約ので、散歩します。","朝ご飯を予約に食べました。","この電車は予約を走ります。"]),prompt:marked("言葉：","予約",""),target:mark});
    case "grammar_form": return simple("文の形に合う文法表現を選んでください。",
      {...q("",["なります","します","あります","います"]),prompt:gap("日本に来てから、もう三年に","。"),target:blank1});
    case "sentence_composition": return simple("四つの言葉を並べて文を作り、★に入るものを選んでください。",{
      prompt:doc({type:"paragraph",children:[{type:"text",text:"私は "},{type:"blank",id:`g${id}-a`},{type:"blank",id:`g${id}-b`},
        {type:"star",id:mark},{type:"blank",id:`g${id}-c`},{type:"text",text:"。"}]}),
      target:mark,options:["毎日","友達と","学校で","勉強します"],correct:3,
    });
    case "text_grammar": return {
      instruction:"文章を読んで、（1）と（2）に入るものを選んでください。",transcript:null,
      stimuli:[content(1,"週末の日記",doc(
        {type:"paragraph",children:[{type:"text",text:"先週の日曜日、朝は雨が降っていました。"},
          {type:"blank",id:blank1,label:"1"},{type:"text",text:"、午後には晴れたので、友達と公園へ行きました。"}]},
        {type:"paragraph",children:[{type:"text",text:"公園は静かで、とても楽しかったです。来週も友達と公園へ"},
          {type:"blank",id:blank2,label:"2"},{type:"text",text:"と思います。"}]},
      ))],
      questions:[
        {...q("（1）に入る言葉はどれですか。",["しかし","だから","例えば","それに"]),target:blank1},
        {...q("（2）に入る表現はどれですか。",["行きたい","行きました","行くでした","行きますでした"]),target:blank2},
      ],
    };
    case "reading_short": return {
      instruction:"短いメッセージを読んで、質問に答えてください。",transcript:null,
      stimuli:[content(1,"田中さんからのメッセージ",text("明日の待ち合わせは、駅の北口に九時です。雨の場合は、北口の喫茶店の中で待っていてください。田中"))],
      questions:[q("晴れた場合、どこで待ち合わせますか。",["駅の北口","駅の南口","喫茶店の二階","図書館の前"]),
        q("待ち合わせは何時ですか。",["八時","九時","十時","十一時"],2)],
    };
    case "reading_medium": return {
      instruction:"文章を読んで、内容に合う答えを選んでください。",transcript:null,
      stimuli:[content(1,"会社の昼休み",doc(
        para("私の会社では、昼休みに近くの公園を歩く人が増えています。以前は、昼ご飯を食べた後も机に座っていました。しかし、午後になると眠くなり、仕事に集中できないことがありました。"),
        para("同僚に誘われて十分ほど散歩してみると、気分が変わり、午後の仕事がしやすくなりました。今では雨の日以外、毎日歩くようにしています。長い時間でなくても、体を動かすことが大切だと思います。"),
      ))],
      questions:[q("筆者が散歩を始めたきっかけは何ですか。",["同僚に誘われたこと","医者に注意されたこと","家が遠くなったこと","昼休みが長くなったこと"]),
        q("筆者は散歩についてどう考えていますか。",["必ず一時間歩くべきだ","雨の日だけ歩くとよい","短い時間でも効果がある","仕事中は動かないほうがよい"],3)],
    };
    case "reading_long": return {
      instruction:"少し長い文章を読んで、理由や筆者の考えを読み取ってください。",transcript:null,
      stimuli:[content(1,"町の図書館と読書会",doc(
        para("私の町の図書館では、月に一度、読書会が開かれている。参加者は同じ本を読んで集まるのではなく、最近読んだ本を一冊ずつ持ってくる。その本を選んだ理由や、印象に残った場面について、順番に紹介するのである。"),
        para("初めて参加したとき、私は専門的な知識がないと話せないのではないかと心配していた。ところが、司会の人は「上手に説明する必要はありません。自分がどう感じたかを話してください」と言った。その言葉を聞いて、私は安心した。"),
        para("ある参加者は料理の本を持ってきた。私はそれまで、読書会で紹介する本は小説だけだと思っていた。しかし、その人が家族と料理した経験を話すと、ほかの参加者からも様々な思い出が語られた。本は、知らない人同士が話すきっかけにもなるのだと気づいた。"),
        para("読書会に通うようになってから、自分では選ばなかった本も読むようになった。すべての本を最後まで読むことを目標にせず、興味を持った部分から楽しんでいる。これからも無理のない形で、本や人との新しい出会いを大切にしたい。"),
      ))],
      questions:[q("筆者が初めての読書会で安心したのはなぜですか。",["自分の感じたことを話せばよいと分かったから","全員が同じ本を読んでいたから","司会が全部説明してくれたから","専門知識の試験がなかったから"]),
        q("読書会を通して筆者に起きた変化は何ですか。",["料理の本しか読まなくなった","興味のなかった種類の本にも目を向けるようになった","本を必ず最後まで読むようになった","人と話すのが嫌いになった"],2)],
    };
    case "reading_integrated": return {
      instruction:"二つのお知らせを比べて、両方の情報から答えてください。",transcript:null,
      stimuli:[
        content(1,"お知らせ A · 市民センター",text("日本語会話教室：毎週土曜日、午前十時から十一時半まで。参加費は一回五百円です。申し込みは前日の金曜日までに電話してください。")),
        content(2,"お知らせ B · 国際交流会",text("日本語で話そう：毎週日曜日、午後二時から四時まで。参加は無料です。予約は不要ですので、直接会場に来てください。")),
      ],
      questions:[q("予約をせずに無料で参加したい人は、どちらに行けばよいですか。",["Aだけ","Bだけ","AとBの両方","どちらも参加できない"],2),
        q("Aに参加する場合、いつまでに申し込みますか。",["土曜日の朝","日曜日の午後","前日の金曜日","一週間前の月曜日"],3)],
    };
    case "reading_thematic": return {
      instruction:"筆者の意見や主張として、最もよいものを選んでください。",transcript:null,
      stimuli:[content(1,"伝える方法を選ぶ",doc(
        para("連絡をするとき、短いメッセージはとても便利だ。相手の都合を気にせずに送ることができ、記録も残る。しかし、複雑な相談を短い言葉だけで伝えようとすると、誤解が生じる場合がある。"),
        para("私は、大切な相談では、まず直接会って話すか電話を使い、決まった内容を後でメッセージにまとめるようにしている。速く伝えることだけを重視するのではなく、相手が正しく理解できるかどうかを考えたい。"),
        para("新しい道具が増えても、一つの方法だけがいつも最適とは限らない。伝える内容と相手の状況に合わせて、方法を選ぶことが必要である。"),
      ))],
      questions:[q("この文章で筆者が最も伝えたいことは何ですか。",["連絡方法は内容と相手に合わせて選ぶべきだ","電話はすべてメッセージに変えるべきだ","速く送れば誤解は起こらない","記録を残す必要はない"]),
        q("筆者は大切な相談をするとき、どうしていますか。",["短いメッセージだけで済ませる","直接話すなどした後、内容をメッセージで確認する","相手から連絡が来るまで待つ","必ず手紙を送る"],2)],
    };
    case "reading_information": return {
      instruction:"案内と表から、必要な情報を探してください。",transcript:null,
      stimuli:[content(1,"市立図書館 · 利用案内",doc(
        para("入館は無料です。本の貸し出しには利用カードが必要です。カードは受付で作れます。"),
        {type:"table",children:[
          {type:"table_row",children:[{type:"table_cell",children:[{type:"text",text:"曜日"}]},{type:"table_cell",children:[{type:"text",text:"開館時間"}]}]},
          {type:"table_row",children:[{type:"table_cell",children:[{type:"text",text:"月〜金"}]},{type:"table_cell",children:[{type:"text",text:"9:00〜18:00"}]}]},
          {type:"table_row",children:[{type:"table_cell",children:[{type:"text",text:"土曜日"}]},{type:"table_cell",children:[{type:"text",text:"10:00〜16:00"}]}]},
          {type:"table_row",children:[{type:"table_cell",children:[{type:"text",text:"日曜日"}]},{type:"table_cell",children:[{type:"text",text:"休館"}]}]},
        ]},
      ))],
      questions:[q("土曜日の午後五時に行くと、図書館はどうなっていますか。",["開いている","閉まっている","カードだけ作れる","無料ではない"],2),
        q("本を借りるために何が必要ですか。",["利用カード","予約した席","入館料","学生証だけ"])],
    };
    default: {
      const name = type.replace("listening_", "");
      const audio: Stimulus = content(1,"音声",doc({type:"audio",asset_version_id:`mock-listening-${name}-v1`}));
      const sets: Record<string, {instruction:string;questions:SampleQuestion[];transcript:string}> = {
        listening_task: {instruction:"会話を聞いて、これからすることを選んでください。",
          questions:[q("男の人は先に何をしますか。",["図書館で本を返す","郵便局で手紙を出す","喫茶店で待つ","会社へ行く"])],
          transcript:"女：図書館の本を返してから、郵便局で手紙を出してください。男：はい、先に本を返します。それから、郵便局へ行きます。"},
        listening_points: {instruction:"お知らせを聞いて、重要な時間や場所を選んでください。",
          questions:[q("会議は何時に始まりますか。",["午前十時","午前十時半","午前十一時","午後十時半"],2)],
          transcript:"会議は午前十時ではなく十時半から。二階の第二会議室。資料は今日中にメールで送ります。"},
        listening_outline: {instruction:"話全体の内容を聞いて、概要を選んでください。",
          questions:[q("何についてのお知らせですか。",["図書館の新しいウェブサイト","図書館の引っ越し","開館時間の短縮","本の値段の変更"])],
          transcript:"来月から新しいウェブサイト。本の予約や貸出期間の延長。開館時間や休館日は変わりません。"},
        listening_utterance: {instruction:"絵の場面を見て、適切な発話を音声の1〜3から選んでください。",
          questions:[q("駅員に何と言いますか。",[],1)],
          transcript:"駅で切符売り場を探しています。1 切符はどこで買えますか。2 切符を食べました。3 駅は昨日でした。"},
        listening_quick: {instruction:"短い発話を聞いて、自然な返答を音声の1〜3から選んでください。",
          questions:[q("店員への返事として最もよいものを選んでください。",[],2)],
          transcript:"袋はご利用ですか。1 昨日でした。2 はい、お願いします。3 駅の前です。"},
        listening_integrated: {instruction:"複数の条件と会話をまとめて考え、答えを選んでください。",
          questions:[q("二人はどの店に行くことにしましたか。",["駅前の店","公園の店","図書館の店","どこにも行かない"],2),
            q("図書館の店を選ばなかったのはなぜですか。",["高いから","人が多いから","火曜日は休みだから","遠いから"],3)],
          transcript:"火曜日。千円以内で静かに勉強したい。駅前1200円で混む、公園900円で静か、図書館800円だが火曜休み。公園に決める。"},
      };
      const sample = sets[type];
      if (!sample) throw new Error(`Missing mock sample: ${type}`);
      return {sharedAudio:type==="listening_integrated",instruction:sample.instruction,questions:sample.questions,transcript:sample.transcript,
        stimuli:type==="listening_utterance"
          ? [content(1,"場面：駅で切符売り場を探しています",doc({type:"image",asset_version_id:"mock-station-v1",alt:"駅で切符売り場を探している人"})),{...audio,position:2}]
          : [audio]};
    }
  }
}