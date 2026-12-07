const fs = require("fs");
const path = require("path");
const root = path.resolve(__dirname, "..");

const have = new Set();
for (const f of ["pinyin_simp.dict.yaml", "jianhuan_fullchar.dict.yaml"]) {
  const body = fs.readFileSync(path.join(root, "data", f), "utf8").split("...")[1] || "";
  for (const line of body.split(/\r?\n/)) {
    const p = line.split("\t");
    if (p.length >= 2 && [...p[0]].length === 1) have.add(p[0]);
  }
}
const unihan = new Set();
const readings = fs.readFileSync(path.join(root, "build", "Unihan_Readings.txt"), "utf8");
for (const line of readings.split(/\r?\n/)) {
  const p = line.split("\t");
  if (p.length >= 3 && p[1] === "kMandarin") unihan.add(String.fromCodePoint(parseInt(p[0].slice(2), 16)));
}
const missing = [...unihan].filter((c) => !have.has(c));
console.log("our single chars:", have.size, "unihan kMandarin chars:", unihan.size, "missing:", missing.length);
if (missing.length) console.log("missing sample:", missing.slice(0, 20).join(" "));