export type Json =
  | string
  | number
  | boolean
  | null
  | { [key: string]: Json | undefined }
  | Json[]

export type Database = {
  // Allows to automatically instantiate createClient with right options
  // instead of createClient<Database, { PostgrestVersion: 'XX' }>(URL, KEY)
  __InternalSupabase: {
    PostgrestVersion: "14.5"
  }
  public: {
    Tables: {
      children: {
        Row: {
          age: number | null
          alarm_test_at: string | null
          device_volume: number | null
          device_volume_at: string | null
          alarm_weekdays: boolean
          alarm_weekends: boolean
          bedtime: string | null
          bedtime_days: string[] | null
          bedtime_duration: number | null
          bedtime_schedule_overrides: Json | null
          breakfast_days: string[] | null
          breakfast_duration: number | null
          breakfast_schedule_overrides: Json | null
          breakfast_time: string | null
          created_at: string
          current_coins: number
          dinner_days: string[] | null
          dinner_duration: number | null
          dinner_schedule_overrides: Json | null
          dinner_time: string | null
          display_mode: string | null
          show_worm: boolean
          household_id: string
          id: string
          lunch_days: string[] | null
          lunch_duration: number | null
          lunch_schedule_overrides: Json | null
          lunch_time: string | null
          name: string
          parent_id: string
          pet_happiness: number
          pet_color: string | null
          pet_outfit: Json | null
          pet_type: string
          rest_dates: string[]
          rest_day_date: string | null
          school_days: string[] | null
          school_duration: number | null
          school_end_time: string | null
          school_schedule_overrides: Json | null
          school_start_time: string | null
          spinning_wheel_options: Json | null
          system_date_overrides: Json | null
          updated_at: string
          wake_days: string[] | null
          wake_duration: number | null
          wake_schedule_overrides: Json | null
          wake_time: string | null
        }
        Insert: {
          age?: number | null
          alarm_test_at?: string | null
          device_volume?: number | null
          device_volume_at?: string | null
          alarm_weekdays?: boolean
          alarm_weekends?: boolean
          bedtime?: string | null
          bedtime_days?: string[] | null
          bedtime_duration?: number | null
          bedtime_schedule_overrides?: Json | null
          breakfast_days?: string[] | null
          breakfast_duration?: number | null
          breakfast_schedule_overrides?: Json | null
          breakfast_time?: string | null
          created_at?: string
          current_coins?: number
          dinner_days?: string[] | null
          dinner_duration?: number | null
          dinner_schedule_overrides?: Json | null
          dinner_time?: string | null
          display_mode?: string | null
          show_worm?: boolean
          household_id: string
          id?: string
          lunch_days?: string[] | null
          lunch_duration?: number | null
          lunch_schedule_overrides?: Json | null
          lunch_time?: string | null
          name: string
          parent_id: string
          pet_happiness?: number
          pet_color?: string | null
          pet_outfit?: Json | null
          pet_type: string
          rest_dates?: string[]
          rest_day_date?: string | null
          school_days?: string[] | null
          school_duration?: number | null
          school_end_time?: string | null
          school_schedule_overrides?: Json | null
          school_start_time?: string | null
          spinning_wheel_options?: Json | null
          system_date_overrides?: Json | null
          updated_at?: string
          wake_days?: string[] | null
          wake_duration?: number | null
          wake_schedule_overrides?: Json | null
          wake_time?: string | null
        }
        Update: {
          age?: number | null
          alarm_test_at?: string | null
          device_volume?: number | null
          device_volume_at?: string | null
          alarm_weekdays?: boolean
          alarm_weekends?: boolean
          bedtime?: string | null
          bedtime_days?: string[] | null
          bedtime_duration?: number | null
          bedtime_schedule_overrides?: Json | null
          breakfast_days?: string[] | null
          breakfast_duration?: number | null
          breakfast_schedule_overrides?: Json | null
          breakfast_time?: string | null
          created_at?: string
          current_coins?: number
          dinner_days?: string[] | null
          dinner_duration?: number | null
          dinner_schedule_overrides?: Json | null
          dinner_time?: string | null
          display_mode?: string | null
          show_worm?: boolean
          household_id?: string
          id?: string
          lunch_days?: string[] | null
          lunch_duration?: number | null
          lunch_schedule_overrides?: Json | null
          lunch_time?: string | null
          name?: string
          parent_id?: string
          pet_happiness?: number
          pet_color?: string | null
          pet_outfit?: Json | null
          pet_type?: string
          rest_dates?: string[]
          rest_day_date?: string | null
          school_days?: string[] | null
          school_duration?: number | null
          school_end_time?: string | null
          school_schedule_overrides?: Json | null
          school_start_time?: string | null
          spinning_wheel_options?: Json | null
          system_date_overrides?: Json | null
          updated_at?: string
          wake_days?: string[] | null
          wake_duration?: number | null
          wake_schedule_overrides?: Json | null
          wake_time?: string | null
        }
        Relationships: [
          {
            foreignKeyName: "children_household_id_fkey"
            columns: ["household_id"]
            isOneToOne: false
            referencedRelation: "households"
            referencedColumns: ["id"]
          },
          {
            foreignKeyName: "children_parent_id_fkey"
            columns: ["parent_id"]
            isOneToOne: false
            referencedRelation: "profiles"
            referencedColumns: ["id"]
          },
        ]
      }
      checklist_templates: {
        Row: {
          created_at: string
          created_by: string | null
          household_id: string
          id: string
          name: string
          steps: Json
        }
        Insert: {
          created_at?: string
          created_by?: string | null
          household_id: string
          id?: string
          name: string
          steps?: Json
        }
        Update: {
          created_at?: string
          created_by?: string | null
          household_id?: string
          id?: string
          name?: string
          steps?: Json
        }
        Relationships: [
          {
            foreignKeyName: "checklist_templates_household_id_fkey"
            columns: ["household_id"]
            isOneToOne: false
            referencedRelation: "households"
            referencedColumns: ["id"]
          },
        ]
      }
      day_notes: {
        Row: {
          child_id: string
          created_at: string
          date: string
          id: string
          text: string
          updated_at: string
        }
        Insert: {
          child_id: string
          created_at?: string
          date: string
          id?: string
          text: string
          updated_at?: string
        }
        Update: {
          child_id?: string
          created_at?: string
          date?: string
          id?: string
          text?: string
          updated_at?: string
        }
        Relationships: [
          {
            foreignKeyName: "day_notes_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
        ]
      }
      free_time_grants: {
        Row: {
          child_id: string
          created_at: string
          created_by: string | null
          id: string
          minutes: number
          starts_at: string
        }
        Insert: {
          child_id: string
          created_at?: string
          created_by?: string | null
          id?: string
          minutes: number
          starts_at?: string
        }
        Update: {
          child_id?: string
          created_at?: string
          created_by?: string | null
          id?: string
          minutes?: number
          starts_at?: string
        }
        Relationships: [
          {
            foreignKeyName: "free_time_grants_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
        ]
      }
      task_time_adds: {
        Row: {
          child_id: string
          created_at: string
          created_by: string | null
          date: string
          id: string
          minutes: number
          task_id: string
        }
        Insert: {
          child_id: string
          created_at?: string
          created_by?: string | null
          date?: string
          id?: string
          minutes: number
          task_id: string
        }
        Update: {
          child_id?: string
          created_at?: string
          created_by?: string | null
          date?: string
          id?: string
          minutes?: number
          task_id?: string
        }
        Relationships: [
          {
            foreignKeyName: "task_time_adds_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
          {
            foreignKeyName: "task_time_adds_task_id_fkey"
            columns: ["task_id"]
            isOneToOne: false
            referencedRelation: "tasks"
            referencedColumns: ["id"]
          },
        ]
      }
      google_calendar_connections: {
        Row: {
          access_token: string | null
          access_token_expires_at: string | null
          calendar_id: string | null
          connected_at: string
          connected_by: string | null
          google_email: string | null
          google_user_id: string
          household_id: string
          refresh_token: string
          scope: string | null
          updated_at: string
          user_id: string
        }
        Insert: {
          access_token?: string | null
          access_token_expires_at?: string | null
          calendar_id?: string | null
          connected_at?: string
          connected_by?: string | null
          google_email?: string | null
          google_user_id: string
          household_id: string
          refresh_token: string
          scope?: string | null
          updated_at?: string
          user_id: string
        }
        Update: {
          access_token?: string | null
          access_token_expires_at?: string | null
          calendar_id?: string | null
          connected_at?: string
          connected_by?: string | null
          google_email?: string | null
          google_user_id?: string
          household_id?: string
          refresh_token?: string
          scope?: string | null
          updated_at?: string
          user_id?: string
        }
        Relationships: [
          {
            foreignKeyName: "google_calendar_connections_household_id_fkey"
            columns: ["household_id"]
            isOneToOne: false
            referencedRelation: "households"
            referencedColumns: ["id"]
          },
        ]
      }
      google_calendar_events: {
        Row: {
          google_event_id: string
          household_id: string
          last_synced_at: string
          source_id: string
          source_table: string
          user_id: string
        }
        Insert: {
          google_event_id: string
          household_id: string
          last_synced_at?: string
          source_id: string
          source_table: string
          user_id: string
        }
        Update: {
          google_event_id?: string
          household_id?: string
          last_synced_at?: string
          source_id?: string
          source_table?: string
          user_id?: string
        }
        Relationships: [
          {
            foreignKeyName: "google_calendar_events_household_id_fkey"
            columns: ["household_id"]
            isOneToOne: false
            referencedRelation: "households"
            referencedColumns: ["id"]
          },
        ]
      }
      holidays: {
        Row: {
          child_id: string
          color: string
          created_at: string
          date: string
          description: string | null
          end_date: string | null
          id: string
          is_no_school: boolean
          name: string
          updated_at: string
        }
        Insert: {
          child_id: string
          color?: string
          created_at?: string
          date: string
          description?: string | null
          end_date?: string | null
          id?: string
          is_no_school?: boolean
          name: string
          updated_at?: string
        }
        Update: {
          child_id?: string
          color?: string
          created_at?: string
          date?: string
          description?: string | null
          end_date?: string | null
          id?: string
          is_no_school?: boolean
          name?: string
          updated_at?: string
        }
        Relationships: [
          {
            foreignKeyName: "holidays_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
        ]
      }
      household_invites: {
        Row: {
          created_at: string
          email: string | null
          expires_at: string
          household_id: string
          id: string
          invited_by: string | null
          redeemed_at: string | null
          redeemed_by: string | null
          token: string
        }
        Insert: {
          created_at?: string
          email?: string | null
          expires_at?: string
          household_id: string
          id?: string
          invited_by?: string | null
          redeemed_at?: string | null
          redeemed_by?: string | null
          token: string
        }
        Update: {
          created_at?: string
          email?: string | null
          expires_at?: string
          household_id?: string
          id?: string
          invited_by?: string | null
          redeemed_at?: string | null
          redeemed_by?: string | null
          token?: string
        }
        Relationships: [
          {
            foreignKeyName: "household_invites_household_id_fkey"
            columns: ["household_id"]
            isOneToOne: false
            referencedRelation: "households"
            referencedColumns: ["id"]
          },
        ]
      }
      household_members: {
        Row: {
          created_at: string
          household_id: string
          role: string
          user_id: string
        }
        Insert: {
          created_at?: string
          household_id: string
          role?: string
          user_id: string
        }
        Update: {
          created_at?: string
          household_id?: string
          role?: string
          user_id?: string
        }
        Relationships: [
          {
            foreignKeyName: "household_members_household_id_fkey"
            columns: ["household_id"]
            isOneToOne: false
            referencedRelation: "households"
            referencedColumns: ["id"]
          },
        ]
      }
      households: {
        Row: {
          created_at: string
          created_by: string | null
          has_parent_pin: boolean
          id: string
          name: string
          parent_pin: string | null
          updated_at: string
        }
        Insert: {
          created_at?: string
          created_by?: string | null
          has_parent_pin?: boolean
          id?: string
          name?: string
          parent_pin?: string | null
          updated_at?: string
        }
        Update: {
          created_at?: string
          created_by?: string | null
          has_parent_pin?: boolean
          id?: string
          name?: string
          parent_pin?: string | null
          updated_at?: string
        }
        Relationships: []
      }
      mytoki_devices: {
        Row: {
          child_id: string
          created_at: string
          created_by: string | null
          id: string
          last_seen_at: string | null
          name: string
          token_hash: string
        }
        Insert: {
          child_id: string
          created_at?: string
          created_by?: string | null
          id?: string
          last_seen_at?: string | null
          name?: string
          token_hash: string
        }
        Update: {
          child_id?: string
          created_at?: string
          created_by?: string | null
          id?: string
          last_seen_at?: string | null
          name?: string
          token_hash?: string
        }
        Relationships: [
          {
            foreignKeyName: "mytoki_devices_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
        ]
      }
      parent_events: {
        Row: {
          child_id: string
          created_at: string
          date: string
          id: string
          notes: string | null
          time: string | null
          title: string
          updated_at: string
        }
        Insert: {
          child_id: string
          created_at?: string
          date: string
          id?: string
          notes?: string | null
          time?: string | null
          title: string
          updated_at?: string
        }
        Update: {
          child_id?: string
          created_at?: string
          date?: string
          id?: string
          notes?: string | null
          time?: string | null
          title?: string
          updated_at?: string
        }
        Relationships: [
          {
            foreignKeyName: "parent_events_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
        ]
      }
      parent_notes: {
        Row: {
          body: string
          child_id: string
          created_at: string
          id: string
          kind: string
          purchase_id: string | null
          reward_name: string | null
          seen_at: string | null
          stars: number | null
        }
        Insert: {
          body: string
          child_id: string
          created_at?: string
          id?: string
          kind: string
          purchase_id?: string | null
          reward_name?: string | null
          seen_at?: string | null
          stars?: number | null
        }
        Update: {
          body?: string
          child_id?: string
          created_at?: string
          id?: string
          kind?: string
          purchase_id?: string | null
          reward_name?: string | null
          seen_at?: string | null
          stars?: number | null
        }
        Relationships: [
          {
            foreignKeyName: "parent_notes_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
          {
            foreignKeyName: "parent_notes_purchase_id_fkey"
            columns: ["purchase_id"]
            isOneToOne: false
            referencedRelation: "reward_purchases"
            referencedColumns: ["id"]
          },
        ]
      }
      profiles: {
        Row: {
          created_at: string
          email: string | null
          full_name: string | null
          id: string
          updated_at: string
        }
        Insert: {
          created_at?: string
          email?: string | null
          full_name?: string | null
          id: string
          updated_at?: string
        }
        Update: {
          created_at?: string
          email?: string | null
          full_name?: string | null
          id?: string
          updated_at?: string
        }
        Relationships: []
      }
      routines: {
        Row: {
          child_id: string
          created_at: string
          days: string[]
          days_mode: string
          id: string
          name: string
          pack: string | null
          sort_order: number
        }
        Insert: {
          child_id: string
          created_at?: string
          days?: string[]
          days_mode?: string
          id?: string
          name: string
          pack?: string | null
          sort_order?: number
        }
        Update: {
          child_id?: string
          created_at?: string
          days?: string[]
          days_mode?: string
          id?: string
          name?: string
          pack?: string | null
          sort_order?: number
        }
        Relationships: [
          {
            foreignKeyName: "routines_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
        ]
      }
      reward_purchases: {
        Row: {
          child_id: string
          coins_spent: number
          id: string
          purchased_at: string
          reward_id: string
          status: string
        }
        Insert: {
          child_id: string
          coins_spent?: number
          id?: string
          purchased_at?: string
          reward_id: string
          status?: string
        }
        Update: {
          child_id?: string
          coins_spent?: number
          id?: string
          purchased_at?: string
          reward_id?: string
          status?: string
        }
        Relationships: [
          {
            foreignKeyName: "reward_purchases_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
          {
            foreignKeyName: "reward_purchases_reward_id_fkey"
            columns: ["reward_id"]
            isOneToOne: false
            referencedRelation: "rewards"
            referencedColumns: ["id"]
          },
        ]
      }
      rewards: {
        Row: {
          child_id: string
          cost: number
          created_at: string
          description: string | null
          id: string
          image_url: string | null
          is_active: boolean
          name: string
          updated_at: string
        }
        Insert: {
          child_id: string
          cost?: number
          created_at?: string
          description?: string | null
          id?: string
          image_url?: string | null
          is_active?: boolean
          name: string
          updated_at?: string
        }
        Update: {
          child_id?: string
          cost?: number
          created_at?: string
          description?: string | null
          id?: string
          image_url?: string | null
          is_active?: boolean
          name?: string
          updated_at?: string
        }
        Relationships: [
          {
            foreignKeyName: "rewards_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
        ]
      }
      task_completions: {
        Row: {
          child_id: string
          coins_earned: number
          completed_at: string
          date: string
          duration_spent: number | null
          id: string
          notes: string | null
          task_id: string
        }
        Insert: {
          child_id: string
          coins_earned?: number
          completed_at?: string
          date?: string
          duration_spent?: number | null
          id?: string
          notes?: string | null
          task_id: string
        }
        Update: {
          child_id?: string
          coins_earned?: number
          completed_at?: string
          date?: string
          duration_spent?: number | null
          id?: string
          notes?: string | null
          task_id?: string
        }
        Relationships: [
          {
            foreignKeyName: "task_completions_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
          {
            foreignKeyName: "task_completions_task_id_fkey"
            columns: ["task_id"]
            isOneToOne: false
            referencedRelation: "tasks"
            referencedColumns: ["id"]
          },
        ]
      }
      task_sessions: {
        Row: {
          child_id: string
          ended_at: string | null
          id: string
          is_active: boolean
          kind: string
          started_at: string
          task_id: string
          total_duration: number | null
        }
        Insert: {
          child_id: string
          ended_at?: string | null
          id?: string
          is_active?: boolean
          kind?: string
          started_at?: string
          task_id: string
          total_duration?: number | null
        }
        Update: {
          child_id?: string
          ended_at?: string | null
          id?: string
          is_active?: boolean
          kind?: string
          started_at?: string
          task_id?: string
          total_duration?: number | null
        }
        Relationships: [
          {
            foreignKeyName: "task_sessions_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
          {
            foreignKeyName: "task_sessions_task_id_fkey"
            columns: ["task_id"]
            isOneToOne: false
            referencedRelation: "tasks"
            referencedColumns: ["id"]
          },
        ]
      }
      tasks: {
        Row: {
          after_task_id: string | null
          before_task_id: string | null
          repeat_until: string | null
          child_id: string
          coins: number
          created_at: string
          date_overrides: Json | null
          days_override: boolean
          description: string | null
          duration: number | null
          excluded_dates: string[] | null
          icon: string | null
          id: string
          is_active: boolean
          is_event: boolean
          is_fun_time: boolean | null
          is_important: boolean | null
          needs_start: boolean
          is_recurring: boolean
          late_policy: string
          link_id: string | null
          min_duration: number | null
          name: string
          prep_minutes: number
          recurring_days: string[] | null
          routine_id: string | null
          schedule_overrides: Json | null
          scheduled_time: string | null
          sort_order: number
          subtasks: Json | null
          task_date: string | null
          type: string
          updated_at: string
          window_end: string | null
          window_start: string | null
        }
        Insert: {
          after_task_id?: string | null
          before_task_id?: string | null
          repeat_until?: string | null
          child_id: string
          coins?: number
          created_at?: string
          date_overrides?: Json | null
          days_override?: boolean
          description?: string | null
          duration?: number | null
          excluded_dates?: string[] | null
          icon?: string | null
          id?: string
          is_active?: boolean
          is_event?: boolean
          is_fun_time?: boolean | null
          is_important?: boolean | null
          needs_start?: boolean
          is_recurring?: boolean
          late_policy?: string
          link_id?: string | null
          min_duration?: number | null
          name: string
          prep_minutes?: number
          recurring_days?: string[] | null
          routine_id?: string | null
          schedule_overrides?: Json | null
          scheduled_time?: string | null
          sort_order?: number
          subtasks?: Json | null
          task_date?: string | null
          type: string
          updated_at?: string
          window_end?: string | null
          window_start?: string | null
        }
        Update: {
          after_task_id?: string | null
          before_task_id?: string | null
          repeat_until?: string | null
          child_id?: string
          coins?: number
          created_at?: string
          date_overrides?: Json | null
          days_override?: boolean
          description?: string | null
          duration?: number | null
          excluded_dates?: string[] | null
          icon?: string | null
          id?: string
          is_active?: boolean
          is_event?: boolean
          is_fun_time?: boolean | null
          is_important?: boolean | null
          needs_start?: boolean
          is_recurring?: boolean
          late_policy?: string
          link_id?: string | null
          min_duration?: number | null
          name?: string
          prep_minutes?: number
          recurring_days?: string[] | null
          routine_id?: string | null
          schedule_overrides?: Json | null
          scheduled_time?: string | null
          sort_order?: number
          subtasks?: Json | null
          task_date?: string | null
          type?: string
          updated_at?: string
          window_end?: string | null
          window_start?: string | null
        }
        Relationships: [
          {
            foreignKeyName: "tasks_child_id_fkey"
            columns: ["child_id"]
            isOneToOne: false
            referencedRelation: "children"
            referencedColumns: ["id"]
          },
        ]
      }
    }
    Views: {
      google_calendar_status: {
        Row: {
          calendar_id: string | null
          connected_at: string | null
          google_email: string | null
          household_id: string | null
          updated_at: string | null
          user_id: string | null
        }
        Insert: {
          calendar_id?: string | null
          connected_at?: string | null
          google_email?: string | null
          household_id?: string | null
          updated_at?: string | null
          user_id?: string | null
        }
        Update: {
          calendar_id?: string | null
          connected_at?: string | null
          google_email?: string | null
          household_id?: string | null
          updated_at?: string | null
          user_id?: string | null
        }
        Relationships: [
          {
            foreignKeyName: "google_calendar_connections_household_id_fkey"
            columns: ["household_id"]
            isOneToOne: false
            referencedRelation: "households"
            referencedColumns: ["id"]
          },
        ]
      }
    }
    Functions: {
      adjust_child_coins: {
        Args: { p_child_id: string; p_delta: number }
        Returns: number
      }
      approve_reward_purchase: {
        Args: { p_purchase_id: string }
        Returns: Json
      }
      get_google_calendar_status: {
        Args: { hid: string }
        Returns: {
          calendar_id: string
          connected_at: string
          google_email: string
          household_id: string
        }[]
      }
      give_completion_stars: {
        Args: { p_completion_id: string; p_stars: number }
        Returns: number
      }
      is_household_member: { Args: { hid: string }; Returns: boolean }
      is_household_owner: { Args: { hid: string }; Returns: boolean }
      peek_household_invite: { Args: { invite_token: string }; Returns: Json }
      redeem_household_invite: {
        Args: { invite_token: string; bring_children?: boolean }
        Returns: string
      }
      redeem_reward_for_child: { Args: { p_reward_id: string }; Returns: Json }
      refund_reward_purchase: { Args: { p_purchase_id: string }; Returns: Json }
      set_parent_pin: {
        Args: { p_household: string; p_pin: string | null }
        Returns: undefined
      }
      shares_household_with: { Args: { other_user: string }; Returns: boolean }
      undo_task_completion: { Args: { p_completion_id: string }; Returns: Json }
      verify_parent_pin: {
        Args: { p_household: string; p_pin: string }
        Returns: boolean
      }
    }
    Enums: {
      [_ in never]: never
    }
    CompositeTypes: {
      [_ in never]: never
    }
  }
}

type DatabaseWithoutInternals = Omit<Database, "__InternalSupabase">

type DefaultSchema = DatabaseWithoutInternals[Extract<keyof Database, "public">]

export type Tables<
  DefaultSchemaTableNameOrOptions extends
    | keyof (DefaultSchema["Tables"] & DefaultSchema["Views"])
    | { schema: keyof DatabaseWithoutInternals },
  TableName extends (DefaultSchemaTableNameOrOptions extends {
    schema: keyof DatabaseWithoutInternals
  }
    ? keyof (DatabaseWithoutInternals[DefaultSchemaTableNameOrOptions["schema"]]["Tables"] &
        DatabaseWithoutInternals[DefaultSchemaTableNameOrOptions["schema"]]["Views"])
    : never) = never,
> = DefaultSchemaTableNameOrOptions extends {
  schema: keyof DatabaseWithoutInternals
}
  ? (DatabaseWithoutInternals[DefaultSchemaTableNameOrOptions["schema"]]["Tables"] &
      DatabaseWithoutInternals[DefaultSchemaTableNameOrOptions["schema"]]["Views"])[TableName] extends {
      Row: infer R
    }
    ? R
    : never
  : DefaultSchemaTableNameOrOptions extends keyof (DefaultSchema["Tables"] &
        DefaultSchema["Views"])
    ? (DefaultSchema["Tables"] &
        DefaultSchema["Views"])[DefaultSchemaTableNameOrOptions] extends {
        Row: infer R
      }
      ? R
      : never
    : never

export type TablesInsert<
  DefaultSchemaTableNameOrOptions extends
    | keyof DefaultSchema["Tables"]
    | { schema: keyof DatabaseWithoutInternals },
  TableName extends (DefaultSchemaTableNameOrOptions extends {
    schema: keyof DatabaseWithoutInternals
  }
    ? keyof DatabaseWithoutInternals[DefaultSchemaTableNameOrOptions["schema"]]["Tables"]
    : never) = never,
> = DefaultSchemaTableNameOrOptions extends {
  schema: keyof DatabaseWithoutInternals
}
  ? DatabaseWithoutInternals[DefaultSchemaTableNameOrOptions["schema"]]["Tables"][TableName] extends {
      Insert: infer I
    }
    ? I
    : never
  : DefaultSchemaTableNameOrOptions extends keyof DefaultSchema["Tables"]
    ? DefaultSchema["Tables"][DefaultSchemaTableNameOrOptions] extends {
        Insert: infer I
      }
      ? I
      : never
    : never

export type TablesUpdate<
  DefaultSchemaTableNameOrOptions extends
    | keyof DefaultSchema["Tables"]
    | { schema: keyof DatabaseWithoutInternals },
  TableName extends (DefaultSchemaTableNameOrOptions extends {
    schema: keyof DatabaseWithoutInternals
  }
    ? keyof DatabaseWithoutInternals[DefaultSchemaTableNameOrOptions["schema"]]["Tables"]
    : never) = never,
> = DefaultSchemaTableNameOrOptions extends {
  schema: keyof DatabaseWithoutInternals
}
  ? DatabaseWithoutInternals[DefaultSchemaTableNameOrOptions["schema"]]["Tables"][TableName] extends {
      Update: infer U
    }
    ? U
    : never
  : DefaultSchemaTableNameOrOptions extends keyof DefaultSchema["Tables"]
    ? DefaultSchema["Tables"][DefaultSchemaTableNameOrOptions] extends {
        Update: infer U
      }
      ? U
      : never
    : never

export type Enums<
  DefaultSchemaEnumNameOrOptions extends
    | keyof DefaultSchema["Enums"]
    | { schema: keyof DatabaseWithoutInternals },
  EnumName extends (DefaultSchemaEnumNameOrOptions extends {
    schema: keyof DatabaseWithoutInternals
  }
    ? keyof DatabaseWithoutInternals[DefaultSchemaEnumNameOrOptions["schema"]]["Enums"]
    : never) = never,
> = DefaultSchemaEnumNameOrOptions extends {
  schema: keyof DatabaseWithoutInternals
}
  ? DatabaseWithoutInternals[DefaultSchemaEnumNameOrOptions["schema"]]["Enums"][EnumName]
  : DefaultSchemaEnumNameOrOptions extends keyof DefaultSchema["Enums"]
    ? DefaultSchema["Enums"][DefaultSchemaEnumNameOrOptions]
    : never

export type CompositeTypes<
  PublicCompositeTypeNameOrOptions extends
    | keyof DefaultSchema["CompositeTypes"]
    | { schema: keyof DatabaseWithoutInternals },
  CompositeTypeName extends (PublicCompositeTypeNameOrOptions extends {
    schema: keyof DatabaseWithoutInternals
  }
    ? keyof DatabaseWithoutInternals[PublicCompositeTypeNameOrOptions["schema"]]["CompositeTypes"]
    : never) = never,
> = PublicCompositeTypeNameOrOptions extends {
  schema: keyof DatabaseWithoutInternals
}
  ? DatabaseWithoutInternals[PublicCompositeTypeNameOrOptions["schema"]]["CompositeTypes"][CompositeTypeName]
  : PublicCompositeTypeNameOrOptions extends keyof DefaultSchema["CompositeTypes"]
    ? DefaultSchema["CompositeTypes"][PublicCompositeTypeNameOrOptions]
    : never

export const Constants = {
  public: {
    Enums: {},
  },
} as const
