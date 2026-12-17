local luna = require('luna')
require('task_cleanup')
luna.start(function() os.exit(2) end)
error('expected entry_error_queued')
