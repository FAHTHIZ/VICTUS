// Small progressive enhancements; every page works without them.
(function () {
  var btn = document.querySelector('.menu-btn');
  var nav = document.querySelector('.nav');
  if (btn && nav) {
    btn.addEventListener('click', function () {
      var open = nav.classList.toggle('open');
      btn.setAttribute('aria-expanded', open ? 'true' : 'false');
    });
  }

  // Copy buttons on command blocks.
  document.querySelectorAll('.code').forEach(function (block) {
    var pre = block.querySelector('pre');
    if (!pre) return;
    var b = document.createElement('button');
    b.className = 'copy';
    b.type = 'button';
    b.textContent = 'Copy';
    b.addEventListener('click', function () {
      var text = pre.innerText.split('\n').filter(function (l) { return !/^\s*#/.test(l); })
        .map(function (l) { return l.replace(/\s+#.*$/, ''); }).join('\n').trim();
      var done = function () { b.textContent = 'Copied'; setTimeout(function () { b.textContent = 'Copy'; }, 1500); };
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(text).then(done, function () { b.textContent = 'Select and copy'; });
      } else { b.textContent = 'Select and copy'; }
    });
    block.appendChild(b);
  });

  // Click a screenshot to see it full size.
  var box = document.createElement('div');
  box.className = 'lightbox';
  box.setAttribute('role', 'dialog');
  box.setAttribute('aria-label', 'Screenshot, full size');
  var big = document.createElement('img');
  big.alt = '';
  box.appendChild(big);
  document.body.appendChild(box);
  var close = function () { box.classList.remove('open'); };
  box.addEventListener('click', close);
  document.addEventListener('keydown', function (e) { if (e.key === 'Escape') close(); });
  document.querySelectorAll('img.zoom').forEach(function (img) {
    img.addEventListener('click', function () {
      big.src = img.dataset.full || img.currentSrc || img.src;
      big.alt = img.alt;
      box.classList.add('open');
    });
  });

  // Highlight the current step in the table of contents.
  var links = Array.prototype.slice.call(document.querySelectorAll('.toc ol a'));
  if (links.length && 'IntersectionObserver' in window) {
    var byId = {};
    links.forEach(function (a) { byId[a.getAttribute('href').slice(1)] = a; });
    var obs = new IntersectionObserver(function (entries) {
      entries.forEach(function (en) {
        if (en.isIntersecting && byId[en.target.id]) {
          links.forEach(function (a) { a.classList.remove('active'); });
          byId[en.target.id].classList.add('active');
        }
      });
    }, { rootMargin: '-20% 0px -70% 0px' });
    Object.keys(byId).forEach(function (id) { var el = document.getElementById(id); if (el) obs.observe(el); });
  }
})();

// Documentation: mark the current page in the sidebar and search every document (ADR-0486).
(function () {
  var layout = document.querySelector('[data-current]');
  if (layout) {
    var cur = document.querySelector('.dgroup a[data-doc="' + layout.dataset.current + '"]');
    if (cur) { cur.classList.add('on'); cur.setAttribute('aria-current', 'page'); cur.scrollIntoView({ block: 'center' }); }
  }
  document.querySelectorAll('.prose h2[id], .prose h3[id]').forEach(function (h) {
    var a = document.createElement('a');
    a.className = 'hl'; a.href = '#' + h.id; a.textContent = '#'; a.setAttribute('aria-label', 'Link to this section');
    h.appendChild(a);
  });
  var input = document.querySelector('input[data-search]');
  if (!input) return;
  var box = input.closest('label').nextElementSibling, data = null;
  function esc(s) { return s.replace(/[&<>"]/g, function (c) { return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]; }); }
  function load(cb) {
    if (data) return cb();
    fetch(input.dataset.search).then(function (r) { return r.json(); }).then(function (j) { data = j; cb(); }).catch(function () {});
  }
  function run() {
    var q = input.value.trim().toLowerCase();
    if (q.length < 2) { box.hidden = true; return; }
    load(function () {
      var words = q.split(/\s+/), hits = [];
      data.forEach(function (d) {
        var text = d.x.toLowerCase(), title = d.t.toLowerCase(), score = 0, ok = true;
        words.forEach(function (w) {
          var n = text.split(w).length - 1;
          if (!n && title.indexOf(w) < 0) ok = false;
          score += n + (title.indexOf(w) >= 0 ? 50 : 0);
        });
        if (!ok) return;
        d.h.forEach(function (h) {
          var ht = h[1].toLowerCase();
          if (words.every(function (w) { return ht.indexOf(w) >= 0; })) hits.push({ u: d.u + '#' + h[0], t: h[1], s: d.t, score: score + 100 });
        });
        var at = text.indexOf(words[0]), snip = at >= 0 ? d.x.substr(Math.max(0, at - 50), 140) : d.d;
        hits.push({ u: d.u, t: d.t, s: snip, score: score });
      });
      hits.sort(function (a, b) { return b.score - a.score; });
      hits = hits.slice(0, 14);
      var re = new RegExp('(' + words.map(function (w) { return w.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'); }).join('|') + ')', 'gi');
      box.innerHTML = hits.length ? hits.map(function (h) {
        return '<a href="' + h.u + '">' + esc(h.t).replace(re, '<mark>$1</mark>') + '<small>' + esc(h.s).replace(re, '<mark>$1</mark>') + '</small></a>';
      }).join('') : '<p>No matches. Try a component name, a menu item or a command.</p>';
      box.hidden = false;
    });
  }
  var timer;
  input.addEventListener('input', function () { clearTimeout(timer); timer = setTimeout(run, 120); });
  input.addEventListener('keydown', function (e) { if (e.key === 'Escape') { input.value = ''; box.hidden = true; } });
  document.addEventListener('keydown', function (e) {
    if (e.key === '/' && document.activeElement.tagName !== 'INPUT') { e.preventDefault(); input.focus(); }
  });
})();

/* Video courses (ADR-0491): chapter buttons seek the video; the current chapter is highlighted;
   #t=90 in the address starts there. */
(function () {
  var v = document.getElementById('course-video');
  if (!v) return;
  var btns = Array.prototype.slice.call(document.querySelectorAll('.seek'));
  btns.forEach(function (b) {
    b.addEventListener('click', function () {
      v.currentTime = parseFloat(b.dataset.t) + 0.05;
      v.play();
      history.replaceState(null, '', '#t=' + Math.floor(v.currentTime));
    });
  });
  function mark() {
    var cur = null;
    btns.forEach(function (b) { if (parseFloat(b.dataset.t) <= v.currentTime + 0.1) cur = b; });
    btns.forEach(function (b) { b.setAttribute('aria-current', b === cur ? 'true' : 'false'); });
  }
  v.addEventListener('timeupdate', mark);
  var m = /t=(\d+)/.exec(location.hash);
  if (m) v.addEventListener('loadedmetadata', function () { v.currentTime = parseInt(m[1], 10); mark(); }, { once: true });
  document.addEventListener('keydown', function (e) {
    if (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA') return;
    if ((e.key === 'c' || e.key === 'C') && v.textTracks.length) {
      var t = v.textTracks[0];
      t.mode = t.mode === 'showing' ? 'hidden' : 'showing';
    }
  });
})();
