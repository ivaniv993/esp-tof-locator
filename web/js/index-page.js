// Shows the firmware versions from the generated manifests.

if (!("serial" in navigator)) {
  document.getElementById("unsupported").classList.remove("hidden");
}

async function loadVersion(env) {
  const target = document.querySelector(`[data-version-for="${env}"]`);
  try {
    const response = await fetch(`manifest-${env}.json`, { cache: "no-store" });
    if (!response.ok) throw new Error(response.statusText);
    const manifest = await response.json();
    target.textContent = `версія ${manifest.version}`;
  } catch {
    target.textContent = "збірка недоступна";
  }
}

loadVersion("beacon");
loadVersion("tag");
