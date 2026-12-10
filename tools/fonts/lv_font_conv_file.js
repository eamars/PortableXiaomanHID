// Run lv_font_conv with its arguments from a JSON file: Windows cuts a command line at 32 KB, and the bubble's
// characters, as ranges, are longer than that
require('lv_font_conv/lib/cli').run(JSON.parse(require('fs').readFileSync(process.argv[2], 'utf8')))
  .catch(err => { console.error(err.message); process.exit(1); });
