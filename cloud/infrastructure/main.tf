# AWS IoT Core Infrastructure - Terraform Configuration
# Conveyorized Baking Oven Solution

terraform {
  required_version = ">= 1.0"
  
  required_providers {
    aws = {
      source  = "hashicorp/aws"
      version = "~> 5.0"
    }
  }
  
  backend "s3" {
    # Configure in backend-config.hcl
    # bucket = "your-terraform-state-bucket"
    # key    = "oven-iot/terraform.tfstate"
    # region = "us-east-1"
  }
}

provider "aws" {
  region = var.aws_region
  
  default_tags {
    tags = {
      Project     = "ConveyorizedOvenIoT"
      Environment = var.environment
      ManagedBy   = "Terraform"
    }
  }
}

variable "aws_region" {
  description = "AWS region"
  type        = string
  default     = "us-east-1"
}

variable "environment" {
  description = "Environment (dev/staging/prod)"
  type        = string
  default     = "dev"
}

variable "project_name" {
  description = "Project name prefix"
  type        = string
  default     = "oven-iot"
}

# IoT Core Thing Type
resource "aws_iot_thing_type" "oven_device" {
  name = "${var.project_name}-oven-device"
  
  properties {
    description          = "Conveyorized baking oven device"
    searchable_attributes = ["model", "location", "firmware_version"]
  }
}

# IoT Thing Group for fleet management
resource "aws_iot_thing_group" "production_ovens" {
  name = "${var.project_name}-production"
  
  properties {
    description = "Production oven devices"
  }
}

# IoT Policy for device permissions
resource "aws_iot_policy" "oven_device_policy" {
  name = "${var.project_name}-device-policy"
  
  policy = jsonencode({
    Version = "2012-10-17"
    Statement = [
      {
        Effect = "Allow"
        Action = [
          "iot:Connect"
        ]
        Resource = "arn:aws:iot:${var.aws_region}:${data.aws_caller_identity.current.account_id}:client/$${iot:Connection.Thing.ThingName}"
      },
      {
        Effect = "Allow"
        Action = [
          "iot:Publish"
        ]
        Resource = [
          "arn:aws:iot:${var.aws_region}:${data.aws_caller_identity.current.account_id}:topic/dt/oven/$${iot:Connection.Thing.ThingName}/telemetry",
          "arn:aws:iot:${var.aws_region}:${data.aws_caller_identity.current.account_id}:topic/$aws/things/$${iot:Connection.Thing.ThingName}/shadow/*"
        ]
      },
      {
        Effect = "Allow"
        Action = [
          "iot:Subscribe"
        ]
        Resource = [
          "arn:aws:iot:${var.aws_region}:${data.aws_caller_identity.current.account_id}:topicfilter/$aws/things/$${iot:Connection.Thing.ThingName}/shadow/*",
          "arn:aws:iot:${var.aws_region}:${data.aws_caller_identity.current.account_id}:topicfilter/$aws/things/$${iot:Connection.Thing.ThingName}/jobs/*"
        ]
      },
      {
        Effect = "Allow"
        Action = [
          "iot:Receive"
        ]
        Resource = [
          "arn:aws:iot:${var.aws_region}:${data.aws_caller_identity.current.account_id}:topic/$aws/things/$${iot:Connection.Thing.ThingName}/shadow/*",
          "arn:aws:iot:${var.aws_region}:${data.aws_caller_identity.current.account_id}:topic/$aws/things/$${iot:Connection.Thing.ThingName}/jobs/*"
        ]
      },
      {
        Effect = "Allow"
        Action = [
          "iot:UpdateThingShadow",
          "iot:GetThingShadow"
        ]
        Resource = "arn:aws:iot:${var.aws_region}:${data.aws_caller_identity.current.account_id}:thing/$${iot:Connection.Thing.ThingName}"
      }
    ]
  })
}

# Fleet Provisioning Template
resource "aws_iot_provisioning_template" "oven_fleet_provisioning" {
  name        = "${var.project_name}-fleet-provisioning"
  description = "Fleet provisioning template for oven devices"
  
  enabled = true
  
  provisioning_role_arn = aws_iam_role.fleet_provisioning_role.arn
  
  template_body = jsonencode({
    Parameters = {
      SerialNumber = {
        Type = "String"
      }
      AWS::IoT::Certificate::Id = {
        Type = "String"
      }
    }
    Resources = {
      thing = {
        Type = "AWS::IoT::Thing"
        Properties = {
          ThingName = {
            "Fn::Join" = ["", ["oven-", { Ref = "SerialNumber" }]]
          }
          ThingTypeName = aws_iot_thing_type.oven_device.name
          ThingGroups   = [aws_iot_thing_group.production_ovens.name]
        }
      }
      certificate = {
        Type = "AWS::IoT::Certificate"
        Properties = {
          CertificateId = { Ref = "AWS::IoT::Certificate::Id" }
          Status        = "Active"
        }
      }
      policy = {
        Type = "AWS::IoT::Policy"
        Properties = {
          PolicyName = aws_iot_policy.oven_device_policy.name
        }
      }
    }
  })
}

# IAM Role for Fleet Provisioning
resource "aws_iam_role" "fleet_provisioning_role" {
  name = "${var.project_name}-fleet-provisioning-role"
  
  assume_role_policy = jsonencode({
    Version = "2012-10-17"
    Statement = [{
      Effect = "Allow"
      Principal = {
        Service = "iot.amazonaws.com"
      }
      Action = "sts:AssumeRole"
    }]
  })
}

resource "aws_iam_role_policy_attachment" "fleet_provisioning_policy" {
  role       = aws_iam_role.fleet_provisioning_role.name
  policy_arn = "arn:aws:iam::aws:policy/service-role/AWSIoTThingsRegistration"
}

# IoT Topic Rule - Route telemetry to Kinesis Data Stream
resource "aws_iot_topic_rule" "telemetry_to_kinesis" {
  name        = "${replace(var.project_name, "-", "_")}_telemetry_rule"
  description = "Route oven telemetry to Kinesis for processing"
  enabled     = true
  sql         = "SELECT * FROM 'dt/oven/+/telemetry'"
  sql_version = "2016-03-23"
  
  kinesis {
    role_arn      = aws_iam_role.iot_rule_role.arn
    stream_name   = aws_kinesis_stream.telemetry_stream.name
    partition_key = "$${device_id}"
  }
  
  error_action {
    cloudwatch_logs {
      role_arn  = aws_iam_role.iot_rule_role.arn
      log_group_name = aws_cloudwatch_log_group.iot_rules.name
    }
  }
}

# Kinesis Data Stream for telemetry ingestion
resource "aws_kinesis_stream" "telemetry_stream" {
  name             = "${var.project_name}-telemetry"
  shard_count      = 2  # Scale to 10+ for 10k devices
  retention_period = 24
  
  shard_level_metrics = [
    "IncomingBytes",
    "IncomingRecords",
    "OutgoingBytes",
    "OutgoingRecords"
  ]
  
  stream_mode_details {
    stream_mode = "PROVISIONED"  # Use ON_DEMAND for auto-scaling
  }
}

# IAM Role for IoT Topic Rules
resource "aws_iam_role" "iot_rule_role" {
  name = "${var.project_name}-iot-rule-role"
  
  assume_role_policy = jsonencode({
    Version = "2012-10-17"
    Statement = [{
      Effect = "Allow"
      Principal = {
        Service = "iot.amazonaws.com"
      }
      Action = "sts:AssumeRole"
    }]
  })
}

resource "aws_iam_role_policy" "iot_rule_kinesis_policy" {
  name = "${var.project_name}-iot-kinesis-policy"
  role = aws_iam_role.iot_rule_role.id
  
  policy = jsonencode({
    Version = "2012-10-17"
    Statement = [
      {
        Effect = "Allow"
        Action = [
          "kinesis:PutRecord",
          "kinesis:PutRecords"
        ]
        Resource = aws_kinesis_stream.telemetry_stream.arn
      },
      {
        Effect = "Allow"
        Action = [
          "logs:CreateLogGroup",
          "logs:CreateLogStream",
          "logs:PutLogEvents"
        ]
        Resource = "${aws_cloudwatch_log_group.iot_rules.arn}:*"
      }
    ]
  })
}

# Amazon Timestream Database
resource "aws_timestreamwrite_database" "oven_telemetry" {
  database_name = "${replace(var.project_name, "-", "_")}_telemetry_db"
}

resource "aws_timestreamwrite_table" "telemetry_raw" {
  database_name = aws_timestreamwrite_database.oven_telemetry.database_name
  table_name    = "telemetry_raw"
  
  retention_properties {
    memory_store_retention_period_in_hours  = 24
    magnetic_store_retention_period_in_days = 365
  }
  
  magnetic_store_write_properties {
    enable_magnetic_store_writes = true
  }
}

resource "aws_timestreamwrite_table" "anomalies" {
  database_name = aws_timestreamwrite_database.oven_telemetry.database_name
  table_name    = "anomalies"
  
  retention_properties {
    memory_store_retention_period_in_hours  = 24
    magnetic_store_retention_period_in_days = 90
  }
}

# SNS Topic for alerts
resource "aws_sns_topic" "oven_alerts" {
  name = "${var.project_name}-alerts"
}

resource "aws_sns_topic_subscription" "alert_email" {
  topic_arn = aws_sns_topic.oven_alerts.arn
  protocol  = "email"
  endpoint  = var.alert_email
}

variable "alert_email" {
  description = "Email for receiving alerts"
  type        = string
  default     = "ops@example.com"
}

# EventBridge Rule for safety alarms
resource "aws_cloudwatch_event_rule" "safety_alarm" {
  name        = "${var.project_name}-safety-alarm"
  description = "Trigger on safety alarms from oven devices"
  
  event_pattern = jsonencode({
    source      = ["aws.iot"]
    detail-type = ["IoT Topic Rule Match"]
    detail = {
      ruleName = [aws_iot_topic_rule.telemetry_to_kinesis.name]
      payload = {
        alarms = [{
          prefix = "SAFETY"
        }]
      }
    }
  })
}

resource "aws_cloudwatch_event_target" "safety_alarm_sns" {
  rule      = aws_cloudwatch_event_rule.safety_alarm.name
  target_id = "SendToSNS"
  arn       = aws_sns_topic.oven_alerts.arn
}

# Lambda function for telemetry processing
resource "aws_lambda_function" "telemetry_processor" {
  filename         = "${path.module}/../../lambdas/telemetry_processor/deployment.zip"
  function_name    = "${var.project_name}-telemetry-processor"
  role            = aws_iam_role.lambda_telemetry_role.arn
  handler         = "handler.lambda_handler"
  runtime         = "python3.11"
  timeout         = 60
  memory_size     = 512
  
  environment {
    variables = {
      TIMESTREAM_DB    = aws_timestreamwrite_database.oven_telemetry.database_name
      TIMESTREAM_TABLE = aws_timestreamwrite_table.telemetry_raw.table_name
      SNS_TOPIC_ARN    = aws_sns_topic.oven_alerts.arn
      ENVIRONMENT      = var.environment
    }
  }
  
  reserved_concurrent_executions = 100  # Scale for throughput
  
  dead_letter_config {
    target_arn = aws_sqs_queue.lambda_dlq.arn
  }
}

# Lambda event source mapping from Kinesis
resource "aws_lambda_event_source_mapping" "kinesis_to_lambda" {
  event_source_arn  = aws_kinesis_stream.telemetry_stream.arn
  function_name     = aws_lambda_function.telemetry_processor.arn
  starting_position = "LATEST"
  batch_size        = 100
  
  maximum_batching_window_in_seconds = 10
  parallelization_factor             = 2
  
  function_response_types = ["ReportBatchItemFailures"]
}

# IAM Role for Lambda
resource "aws_iam_role" "lambda_telemetry_role" {
  name = "${var.project_name}-lambda-telemetry-role"
  
  assume_role_policy = jsonencode({
    Version = "2012-10-17"
    Statement = [{
      Effect = "Allow"
      Principal = {
        Service = "lambda.amazonaws.com"
      }
      Action = "sts:AssumeRole"
    }]
  })
}

resource "aws_iam_role_policy_attachment" "lambda_basic_execution" {
  role       = aws_iam_role.lambda_telemetry_role.name
  policy_arn = "arn:aws:iam::aws:policy/service-role/AWSLambdaBasicExecutionRole"
}

resource "aws_iam_role_policy" "lambda_telemetry_policy" {
  name = "${var.project_name}-lambda-policy"
  role = aws_iam_role.lambda_telemetry_role.id
  
  policy = jsonencode({
    Version = "2012-10-17"
    Statement = [
      {
        Effect = "Allow"
        Action = [
          "kinesis:GetRecords",
          "kinesis:GetShardIterator",
          "kinesis:DescribeStream",
          "kinesis:ListStreams"
        ]
        Resource = aws_kinesis_stream.telemetry_stream.arn
      },
      {
        Effect = "Allow"
        Action = [
          "timestream:WriteRecords"
        ]
        Resource = aws_timestreamwrite_table.telemetry_raw.arn
      },
      {
        Effect = "Allow"
        Action = [
          "timestream:DescribeEndpoints"
        ]
        Resource = "*"
      },
      {
        Effect = "Allow"
        Action = [
          "sns:Publish"
        ]
        Resource = aws_sns_topic.oven_alerts.arn
      },
      {
        Effect = "Allow"
        Action = [
          "sqs:SendMessage"
        ]
        Resource = aws_sqs_queue.lambda_dlq.arn
      }
    ]
  })
}

# Dead Letter Queue for Lambda failures
resource "aws_sqs_queue" "lambda_dlq" {
  name = "${var.project_name}-lambda-dlq"
  
  message_retention_seconds = 1209600  # 14 days
  
  tags = {
    Purpose = "Lambda DLQ"
  }
}

# CloudWatch Log Groups
resource "aws_cloudwatch_log_group" "iot_rules" {
  name              = "/aws/iot/rules/${var.project_name}"
  retention_in_days = 30
}

resource "aws_cloudwatch_log_group" "lambda_telemetry" {
  name              = "/aws/lambda/${aws_lambda_function.telemetry_processor.function_name}"
  retention_in_days = 30
}

# ECR Repository for Docker images
resource "aws_ecr_repository" "simulator" {
  name = "${var.project_name}-simulator"
  
  image_scanning_configuration {
    scan_on_push = true
  }
}

resource "aws_ecr_repository" "dashboard" {
  name = "${var.project_name}-dashboard"
  
  image_scanning_configuration {
    scan_on_push = true
  }
}

# Data source for current AWS account
data "aws_caller_identity" "current" {}

# Outputs
output "iot_endpoint" {
  description = "AWS IoT Core endpoint"
  value       = data.aws_iot_endpoint.endpoint.endpoint_address
}

output "timestream_database" {
  description = "Timestream database name"
  value       = aws_timestreamwrite_database.oven_telemetry.database_name
}

output "kinesis_stream_arn" {
  description = "Kinesis stream ARN"
  value       = aws_kinesis_stream.telemetry_stream.arn
}

output "sns_topic_arn" {
  description = "SNS alerts topic ARN"
  value       = aws_sns_topic.oven_alerts.arn
}

data "aws_iot_endpoint" "endpoint" {
  endpoint_type = "iot:Data-ATS"
}
