(() => {
  const navToggle = document.querySelector("[data-nav-toggle]");
  const sidebar = document.querySelector(".sidebar");

  if (navToggle && sidebar) {
    navToggle.addEventListener("click", () => {
      const isOpen = sidebar.classList.toggle("open");
      navToggle.setAttribute("aria-expanded", String(isOpen));
    });
  }

  const content = document.querySelector(".content");
  const toc = document.querySelector("[data-toc]");

  if (content && toc) {
    const headings = [...content.querySelectorAll("h2, h3")].filter((heading) => heading.textContent.trim());
    headings.forEach((heading) => {
      if (!heading.id) {
        heading.id = heading.textContent
          .trim()
          .toLowerCase()
          .replace(/`/g, "")
          .replace(/[^a-z0-9]+/g, "-")
          .replace(/^-|-$/g, "");
      }

      const link = document.createElement("a");
      link.href = `#${heading.id}`;
      link.textContent = heading.textContent.trim();
      link.dataset.level = heading.tagName === "H3" ? "3" : "2";
      toc.appendChild(link);
    });
  }

  const addCopyButton = (pre) => {
    const code = pre.querySelector("code");
    if (!code || pre.querySelector(".copy-code")) {
      return;
    }

    const button = document.createElement("button");
    button.type = "button";
    button.className = "copy-code";
    button.textContent = "Copy";
    button.addEventListener("click", async () => {
      try {
        await navigator.clipboard.writeText(code.textContent);
        button.textContent = "Copied";
      } catch {
        // Plain HTTP and restricted browsers may not allow clipboard access.
        window.getSelection().selectAllChildren(code);
        button.textContent = "Selected";
      }
      window.setTimeout(() => {
        button.textContent = "Copy";
      }, 1200);
    });
    pre.appendChild(button);
  };
  document.querySelectorAll("pre").forEach(addCopyButton);

  const toolbar = document.querySelector(".reference-toolbar");
  if (!toolbar) return;
  const filter = toolbar.querySelector("#function-filter");
  const kind = toolbar.querySelector("#function-kind");
  const clear = toolbar.querySelector("[data-clear-filter]");
  const count = toolbar.querySelector("[data-reference-count]");
  const empty = content.querySelector("[data-no-matches]");
  const groups = [];
  const rows = new Map();
  const searchable = new Map();
  let heading;
  for (const element of content.children) {
    if (element.matches("h3")) heading = element;
    if (!element.matches("table") || !heading) continue;

    const entries = [];
    for (const row of element.querySelectorAll("tbody tr")) {
      const cell = row.cells[0];
      const name = cell.textContent.trim();
      if (!/^fin_[a-z0-9_]+$/.test(name)) continue;
      const link = document.createElement("a");
      link.href = `#${name}`;
      link.append(...cell.childNodes);
      cell.append(link);
      row.id = name;
      rows.set(name, row);
      const entry = { row, text: row.textContent.toLowerCase() };
      searchable.set(name, entry);
      entries.push(entry);
    }
    if (entries.length) {
      groups.push({ heading, table: element, entries, link: toc.querySelector(`a[href="#${heading.id}"]`) });
    }
  }

  const update = () => {
    const terms = filter.value.toLowerCase().split(/\s+/).filter(Boolean);
    const active = terms.length > 0 || Boolean(kind.value);
    content.classList.toggle("filtering", active);
    clear.hidden = !active;
    let visible = 0;
    for (const { heading, table, entries, link } of groups) {
      let matches = 0;
      for (const { row, text } of entries) {
        row.hidden = (kind.value !== "" && row.dataset.kind !== kind.value) || !terms.every((term) => text.includes(term));
        if (!row.hidden) matches++;
      }
      table.hidden = heading.hidden = matches === 0;
      if (link) link.hidden = matches === 0;
      visible += matches;
    }
    empty.hidden = visible > 0;
    count.textContent = active ? `${visible} of ${rows.size} functions` : `${visible} documented functions`;
  };

  const url = new URL(location.href);
  filter.value = url.searchParams.get("q") || "";
  const applyFilters = () => {
    update();
    const current = new URL(location.href);
    for (const [key, value] of [["q", filter.value.trim()], ["kind", kind.value]]) {
      if (value) current.searchParams.set(key, value);
      else current.searchParams.delete(key);
    }
    current.hash = "";
    history.replaceState(null, "", current);
    content.scrollIntoView();
  };

  const revealHash = () => {
    const target = document.getElementById(location.hash.slice(1));
    if (!target || !content.contains(target)) return;
    if (target.hidden || (target.matches("h2") && content.classList.contains("filtering"))) {
      filter.value = kind.value = "";
      update();
    }
    target.scrollIntoView();
  };

  toolbar.hidden = false;
  clear.addEventListener("click", () => {
    filter.value = kind.value = "";
    applyFilters();
    filter.focus();
  });
  filter.addEventListener("input", applyFilters);
  kind.addEventListener("change", applyFilters);
  window.addEventListener("hashchange", revealHash);
  update();
  revealHash();

  // Share one generated catalog with SQL tools and agents. Only create a
  // code block and its clipboard handler when the example is first opened.
  const attachCatalog = async () => {
    const response = await fetch(toolbar.dataset.catalog);
    if (!response.ok) throw new Error("Missing function catalog");
    const catalog = (await response.text()).trim().split("\n").map(line => JSON.parse(line));
    for (const { name, kind, parameters, keywords, example } of catalog) {
      const row = rows.get(name);
      if (!row) continue;
      row.dataset.kind = kind;
      searchable.get(name).text += ` ${keywords.toLowerCase()}`;
      const label = document.createElement("span");
      label.className = "function-kind";
      label.textContent = kind;
      row.cells[0].append(label);
      if (parameters.some((signature) => signature.some((parameter) => parameter.includes(":=")))) {
        const signatures = document.createElement("div");
        signatures.className = "function-signature";
        signatures.append("Defaults: ");
        parameters.forEach((signature, index) => {
          if (index) signatures.append(" or ");
          const code = document.createElement("code");
          code.textContent = `(${signature.join(", ")})`;
          signatures.append(code);
        });
        row.cells[1].append(signatures);
      }
      const details = document.createElement("details");
      const summary = document.createElement("summary");
      summary.textContent = "SQL example";
      details.append(summary);
      details.addEventListener("toggle", () => {
        const pre = document.createElement("pre");
        const code = document.createElement("code");
        code.textContent = example;
        pre.append(code);
        addCopyButton(pre);
        details.append(pre);
      }, { once: true });
      row.cells[1].append(details);
    }
    kind.hidden = false;
    kind.value = new URL(location.href).searchParams.get("kind") || "";
    if (!kind.value) kind.value = "";
    update();
    if (document.activeElement === document.body) revealHash();
  };
  attachCatalog().catch(() => {
    content.querySelector("[data-catalog-unavailable]").hidden = false;
  });
})();
