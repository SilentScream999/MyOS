#pragma once
// A local document, passed through the same content process as network pages.
// The last paragraph and the result are created by the JavaScript interpreter.
constexpr char examplePage[]=R"HTML(<!doctype html>
<html><head><title>Browser workshop</title>
<style>
body { margin-left: 16px; width: 640px; }
h1 { font-size: 30px; color: #422d83; }
p { line-height: 27px; }
.label { font-size: 14px; color: #6752be; margin-top: 24px; }
#result { font-size: 24px; color: #007566; }
.generated { color: #6141aa; font-size: 16px; }
</style></head>
<body><p class="label">WYZAR  /  BROWSER LAB</p>
<h1>A page that builds itself</h1>
<p>This page starts with an empty result. JavaScript computes a total,
updates the document and adds a new paragraph. Resize the window to see the text reflow.</p>
<p class="label">CALCULATED IN THIS TAB</p>
<p id="result"></p>
<p><button id="add" style="color:#3453bf">Add another number</button></p>
<script>
const numbers = [3, 5, 8, 13, 21];
const result = document.getElementById("result");
function renderSum() {
    const sum = numbers.reduce((a, b) => a + b, 0);
    result.textContent = numbers.join(" + ") + " = " + sum;
}
document.addEventListener("DOMContentLoaded", renderSum);
const add = document.body.querySelector("#add");
add.addEventListener("click", () => {
    numbers.push(numbers[numbers.length-1] + numbers[numbers.length-2]);
    Promise.resolve().then(renderSum);
    result.style.color = "#ab4064";
    setTimeout(() => { result.style.color = "#1a6596"; }, 650);
});
const note = document.createElement("p");
note.textContent = "The content process added this line after parsing the page.";
note.classList.add("generated");
document.body.appendChild(note);
document.title = "Browser lab";
</script></body></html>)HTML";
