# 4D Write

[English](README.md) | 日本語

[4D](https://jp.4d.com)のためのワープロプラグインです。フォームの上で手紙や報告書を書けます。コードを使えばレコードの値を差し込み、印刷し、Word、RTF、HTML、PDFのファイルとして保存できます。

![エディター](docs/manual/images/editor-ja.png)

```4d
$doc:=cs.Write.Document.new()
$doc.paragraph("Dear ").expression("name").text(",")
$doc.paragraph("We meet on Thursday.")
$doc.merge($members; {folder: $folder; name: "id"; extension: ".pdf"})
$doc.close()
```

4D 2004付属の4D Writeプラグインの109コマンドと、それより古い49コマンドを備えているので、以前のコードが再び動きます。以前のプラグインで保存した文書は、先に変換が必要です。方法は[移行ガイド](docs/migration/README.md)（英語）にあります。

## インストール

`Write.bundle`をプロジェクトの`Plugins`フォルダにコピーします。クラスを使う場合は`WriteKit.4dbase`を`Components`にコピーします。4D 21 LTS以降が必要です。

macOS 14以降（AppleシリコンとIntel）とWindows x64向けです。Windows版はビルドと自動テストが済んでいますが、手作業の確認は一部残っています。テスト済みの範囲は[現在の状況](docs/STATUS.md)（英語）をご覧ください。

## 使い方を学ぶ

- [チュートリアル](Samples/WriteTutorial/README.md)：実行できる10レッスン（英語）
- [マニュアル](docs/manual/README.md)と[コマンドリファレンス](docs/manual/reference/README.md)（英語）
- 4D Write 2004からの[移行ガイド](docs/migration/README.md)（英語）
- [製品パンフレット](docs/brochure/4D-Write-brochure.ja.pdf)

ビルド方法とリリース手順は[英語版](README.md#build-on-macos)をご覧ください。

## ライセンス

[MIT](LICENSE)。Skia、lexborなどのライブラリには[それぞれのライセンス](THIRD-PARTY-NOTICES)が適用されます。4Dは4D SASの商標です。
