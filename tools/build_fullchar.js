const fs = require("fs");
const path = require("path");
const root = path.resolve(__dirname, "..");

// Complete hanzi coverage from Unicode Unihan kMandarin (Unicode Data Files
// license, permissive for closed-source commercial use). Only chars missing
// from pinyin_simp are added, at low weight so common chars still lead.
const toneMap = {
  "ā": "a", "á": "a", "ǎ": "a", "à": "a",
  "ē": "e", "é": "e", "ě": "e", "è": "e",
  "ī": "i", "í": "i", "ǐ": "i", "ì": "i",
  "ō": "o", "ó": "o", "ǒ": "o", "ò": "o",
  "ū": "u", "ú": "u", "ǔ": "u", "ù": "u",
  "ǖ": "v", "ǘ": "v", "ǚ": "v", "ǜ": "v", "ü": "v",
  "ê": "e", "ń": "n", "ň": "n", "ǹ": "n", "ḿ": "m",
};
function plain(s) {
  let out = "";
  for (const ch of s) out += toneMap[ch] || ch;
  return out.toLowerCase();
}

const have = new Set();
const simp = fs.readFileSync(path.join(root, "data", "pinyin_simp.dict.yaml"), "utf8").split("...")[1] || "";
for (const line of simp.split(/\r?\n/)) {
  const p = line.split("\t");
  if (p.length >= 2 && p[0]) have.add(p[0]);
}

const readings = fs.readFileSync(path.join(root, "build", "Unihan_Readings.txt"), "utf8");
const entries = [];
const seen = new Set();
for (const line of readings.split(/\r?\n/)) {
  const p = line.split("\t");
  if (p.length < 3 || p[1] !== "kMandarin") continue;
  const cp = parseInt(p[0].slice(2), 16);
  const ch = String.fromCodePoint(cp);
  if (have.has(ch)) continue;
  for (const raw of p[2].split(/\s+/)) {
    const code = plain(raw);
    if (!/^[a-z]+$/.test(code)) continue;
    const key = ch + "\t" + code;
    if (seen.has(key)) continue;
    seen.add(key);
    entries.push(key + "\t1");
  }
}
const header = "# Rime dictionary\n# encoding: utf-8\n# Complete-hanzi coverage from Unicode Unihan kMandarin (Unicode Data Files license).\n---\nname: jianhuan_fullchar\nversion: \"0.1\"\nsort: by_weight\n...\n";
fs.writeFileSync(path.join(root, "data", "jianhuan_fullchar.dict.yaml"), header + entries.join("\n") + "\n");
console.log("fullchar entries", entries.length);