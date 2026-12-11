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

  const filter = document.querySelector("#function-filter");
  const count = document.querySelector("[data-reference-count]");
  if (filter) {
    const clear = document.querySelector("[data-clear-filter]");
    const groups = [];
    const rows = new Map();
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
        entries.push({ row, text: row.textContent.toLowerCase() });
      }
      if (entries.length) {
        groups.push({ heading, table: element, entries, link: toc.querySelector(`a[href="#${heading.id}"]`) });
      }
    }

    const update = () => {
      const terms = filter.value.toLowerCase().split(/\s+/).filter(Boolean);
      const active = terms.length > 0;
      content.classList.toggle("filtering", active);
      clear.hidden = !active;
      let visible = 0;
      for (const { heading, table, entries, link } of groups) {
        let matches = 0;
        for (const { row, text } of entries) {
          row.hidden = !terms.every((term) => text.includes(term));
          if (!row.hidden) matches++;
        }
        table.hidden = heading.hidden = matches === 0;
        if (link) link.hidden = matches === 0;
        visible += matches;
      }
      count.textContent = active ? `${visible} of ${rows.size} functions` : `${visible} documented functions`;
    };

    const reset = () => {
      filter.value = "";
      update();
    };
    const revealHash = () => {
      const row = rows.get(location.hash.slice(1));
      if (row?.hidden) reset();
      if (row) row.scrollIntoView();
    };
    clear.addEventListener("click", () => {
      reset();
      filter.focus();
    });
    filter.addEventListener("input", () => {
      update();
      content.scrollIntoView();
    });
    window.addEventListener("hashchange", revealHash);
    update();
    revealHash();

    // Read the same self-contained SQL that runs in make check. Repeated
    // headers describe overloads of a single example.
    const attachExamples = async () => {
      const response = await fetch(filter.closest("[data-examples]").dataset.examples);
      if (!response.ok) return;
      const sql = await response.text();
      for (const block of sql.split(/^-- (?=fin_)/m)) {
        const [header, ...lines] = block.split("\n");
        const name = header.split("(")[0].trim();
        const row = rows.get(name);
        const example = lines.join("\n").trim();
        if (!row || !example) continue;
        const details = document.createElement("details");
        const summary = document.createElement("summary");
        summary.textContent = "SQL example";
        const pre = document.createElement("pre");
        const code = document.createElement("code");
        code.textContent = example;
        pre.append(code);
        addCopyButton(pre);
        details.append(summary, pre);
        row.cells[1].append(details);
      }
      // Adding the controls changes the position of deep-linked rows.
      if (location.hash && document.activeElement === document.body) revealHash();
    };
    attachExamples().catch(() => {
      // The reference and its standalone SQL link also work offline.
    });
  }
})();
