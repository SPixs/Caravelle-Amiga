let n = 0;
const r = document.getElementById("r");
document.getElementById("a").textContent = "Dedans " + new URL(location.href).searchParams.get("nom") + " " + innerWidth + " " + document.getElementById("a").offsetWidth;
addEventListener("message", (e) => { r.textContent = e.data.reponse.join(" et ") + " " + (e.source === parent) + " " + (parent !== window); });
document.getElementById("b").onclick = () => { parent.postMessage({ dit: "clic" + ++n }, "*"); r.textContent = "cliqué " + n; };
parent.postMessage({ dit: "bonjour" }, "*");
