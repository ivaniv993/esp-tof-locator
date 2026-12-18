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
    // Version in the URL: the browser must not hand out a cached older file.
    const link = document.querySelector(`[data-bin-for="${env}"]`);
    if (link) {
      link.href = `firmware/${env}/firmware.bin?v=${encodeURIComponent(manifest.version)}`;
      link.download = `tof-${env}-${manifest.version}.bin`;
    }
  } catch {
    target.textContent = "збірка недоступна";
  }
}

loadVersion("beacon");
loadVersion("tag");
